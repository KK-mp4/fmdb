//! Supported schematic entities and the two Dryhb input formats.
use crate::engine::Engine;
use anyhow::{bail, ensure, Context, Result};
use fmdb_core::{transform::Transform, Pos};
use nucleation::{Entity, NbtValue, UniversalSchematic};

fn number(value: &NbtValue) -> Result<f64> {
    let value = match value {
        NbtValue::Byte(v) => f64::from(*v),
        NbtValue::Short(v) => f64::from(*v),
        NbtValue::Int(v) => f64::from(*v),
        NbtValue::Long(v) => *v as f64,
        NbtValue::Float(v) => f64::from(*v),
        NbtValue::Double(v) => *v,
        NbtValue::Boolean(v) => f64::from(u8::from(*v)),
        _ => bail!("expected numeric entity data"),
    };
    ensure!(value.is_finite(), "non-finite entity data");
    Ok(value)
}

fn field(entity: &Entity, key: &str, default: f64) -> Result<f64> {
    let canonical = match key {
        "Fuse" => "fuse",
        "FallDistance" => "fall_distance",
        key => key,
    };
    entity
        .nbt
        .get(canonical)
        .or_else(|| entity.nbt.get(key))
        .map(number)
        .unwrap_or(Ok(default))
}

fn motion(entity: &Entity) -> Result<[f64; 3]> {
    match entity.nbt.get("Motion") {
        None => Ok([0.; 3]),
        Some(NbtValue::List(values)) if values.len() == 3 => Ok([
            number(&values[0])?,
            number(&values[1])?,
            number(&values[2])?,
        ]),
        _ => bail!("invalid entity Motion"),
    }
}

fn falling_block(entity: &Entity) -> Result<&str> {
    match entity.nbt.get("BlockState") {
        Some(NbtValue::Compound(state)) => match state.get("id").or_else(|| state.get("Name")) {
            Some(NbtValue::String(name)) => Ok(name.strip_prefix("minecraft:").unwrap_or(name)),
            _ => bail!("falling block has no BlockState.Name"),
        },
        _ => bail!("falling block has no BlockState"),
    }
}

fn falling_facing(entity: &Entity) -> Result<&str> {
    let facing = match entity.nbt.get("BlockState") {
        Some(NbtValue::Compound(state)) => {
            match state.get("properties").or_else(|| state.get("Properties")) {
                Some(NbtValue::Compound(properties)) => match properties.get("facing") {
                    Some(NbtValue::String(facing)) => facing.as_str(),
                    None => "north",
                    _ => bail!("invalid falling-block facing"),
                },
                None => "north",
                _ => bail!("invalid falling-block properties"),
            }
        }
        _ => bail!("falling block has no BlockState"),
    };
    ensure!(
        ["north", "south", "east", "west"].contains(&facing),
        "invalid falling-block facing {facing}"
    );
    Ok(facing)
}

pub(crate) fn extract(schematic: &UniversalSchematic) -> Result<Vec<Entity>> {
    let regions = schematic.get_all_regions();
    let mut names: Vec<_> = regions.keys().collect();
    names.sort();
    let mut entities = Vec::new();
    for name in names {
        for entity in &regions[name].entities {
            let mut entity = entity.clone();
            let id = entity.id.strip_prefix("minecraft:").unwrap_or(&entity.id);
            entity.id = format!(
                "minecraft:{}",
                match id {
                    "PrimedTnt" | "TNTPrimed" => "tnt",
                    "FallingSand" => "falling_block",
                    "MinecartRideable" => "minecart",
                    "MinecartChest" => "chest_minecart",
                    "MinecartHopper" => "hopper_minecart",
                    "MinecartFurnace" => "furnace_minecart",
                    id => id,
                }
            );
            if let Some(NbtValue::Compound(state)) = entity.nbt.get_mut("BlockState") {
                for (old, canonical) in [("Name", "id"), ("Properties", "properties")] {
                    if !state.contains_key(canonical) {
                        if let Some(value) = state.remove(old) {
                            state.insert(canonical.into(), value);
                        }
                    }
                }
            }
            if entity.id == "minecraft:falling_block"
                && !entity.nbt.contains_key("BlockState")
                && entity.nbt.contains_key("TileID")
            {
                let id = field(&entity, "TileID", 0.)? as i32;
                let data = field(&entity, "Data", 0.)? as i32 & 15;
                let state = nucleation::dataconverter::flattening::get_nbt_for_id((id << 4) | data);
                let state = nucleation::BlockState::from_nbt(&state.to_quartz_nbt())
                    .map_err(anyhow::Error::msg)?;
                let mut block_state = std::collections::HashMap::from([(
                    "id".into(),
                    NbtValue::String(state.name.to_string()),
                )]);
                if !state.properties.is_empty() {
                    block_state.insert(
                        "properties".into(),
                        NbtValue::Compound(
                            state
                                .properties
                                .iter()
                                .map(|(k, v)| (k.to_string(), NbtValue::String(v.to_string())))
                                .collect(),
                        ),
                    );
                }
                entity
                    .nbt
                    .insert("BlockState".into(), NbtValue::Compound(block_state));
                entity.nbt.remove("TileID");
                entity.nbt.remove("Data");
            }
            if let Some(NbtValue::List(items)) = entity.nbt.get_mut("Items") {
                for item in items {
                    if let NbtValue::Compound(item) = item {
                        for key in ["components", "tag"] {
                            if matches!(item.get(key), Some(NbtValue::Compound(value)) if value.is_empty())
                            {
                                item.remove(key);
                            }
                        }
                    }
                }
            }
            // Version conversion can omit an explicit zero fall distance.
            if matches!(entity.nbt.get("fall_distance"), Some(NbtValue::Double(0.0))) {
                entity.nbt.remove("fall_distance");
            }
            // Version conversion materializes these default display states. They do
            // not change an entity and must compare equal to an omitted default.
            let default_state = |value: Option<&NbtValue>, expected: &str| match value {
                Some(NbtValue::Compound(state)) if state.len() == 1 => {
                    matches!(state.get("id").or_else(|| state.get("Name")), Some(NbtValue::String(name)) if name == expected)
                }
                _ => false,
            };
            if entity.id.ends_with("minecart")
                && default_state(entity.nbt.get("DisplayState"), "minecraft:air")
            {
                entity.nbt.remove("DisplayState");
            }
            if entity.id == "minecraft:tnt"
                && default_state(entity.nbt.get("block_state"), "minecraft:tnt")
            {
                entity.nbt.remove("block_state");
            }
            // Validate all data before any native parser runs (the upstream parsers may exit).
            line(&entity, Engine::Mc112CoreTnt, 0)?;
            entities.push(entity);
            ensure!(entities.len() <= 256, "Dryhb entity limit exceeded (256)");
        }
    }
    Ok(entities)
}

fn slots(entity: &Entity) -> Result<String> {
    let size = if entity.id.ends_with("chest_minecart") {
        27
    } else {
        5
    };
    let mut slots = vec![String::new(); size];
    let Some(items) = entity.nbt.get("Items") else {
        return Ok(slots.join(","));
    };
    let NbtValue::List(items) = items else {
        bail!("invalid minecart Items");
    };
    for item in items {
        let NbtValue::Compound(item) = item else {
            bail!("invalid minecart item");
        };
        let slot = number(item.get("Slot").context("item has no Slot")?)?;
        ensure!(
            slot >= 0. && slot < size as f64 && slot.fract() == 0.,
            "invalid minecart slot"
        );
        let Some(NbtValue::String(id)) = item.get("id") else {
            bail!("item has no id");
        };
        let id = id.strip_prefix("minecraft:").unwrap_or(id);
        let max = match id {
            "stone" | "dirt" | "cobblestone" | "redstone" | "iron_ingot" => 64.,
            "ender_pearl" | "snowball" | "egg" | "bucket" => 16.,
            "diamond_sword" | "iron_shovel" | "saddle" => 1.,
            _ => bail!("unsupported minecart item {id}"),
        };
        let count = number(
            item.get("Count")
                .or_else(|| item.get("count"))
                .context("item has no count")?,
        )?;
        ensure!(
            count >= 1. && count <= max && count.fract() == 0.,
            "invalid minecart item count"
        );
        ensure!(slots[slot as usize].is_empty(), "duplicate minecart slot");
        slots[slot as usize] = format!("{id}*{count}");
    }
    Ok(slots.join(","))
}

pub(crate) fn line(entity: &Entity, engine: Engine, dy: i32) -> Result<String> {
    let (x, y, z) = entity.position;
    ensure!(
        [x, y, z]
            .iter()
            .all(|v| v.is_finite() && v.abs() < 30_000_000.),
        "invalid entity position"
    );
    for key in ["NoGravity", "NoPhysics"] {
        ensure!(field(entity, key, 0.)? == 0., "unsupported entity {key}");
    }
    for key in ["Passengers", "Riding", "LootTable", "TileEntityData"] {
        ensure!(!entity.nbt.contains_key(key), "unsupported entity {key}");
    }
    let [vx, vy, vz] = motion(entity)?;
    let mut y = y + f64::from(dy);
    let modern = matches!(engine, Engine::Mc115CoreTnt | Engine::Mc263CoreTnt);
    let kind = entity.id.strip_prefix("minecraft:").unwrap_or(&entity.id);
    let kind = if kind == "tnt" && modern {
        "primed_tnt"
    } else {
        kind
    };
    let prefix = format!("entity {kind} {x} {y} {z}");
    let mut line = match kind {
        "tnt" | "primed_tnt" => format!(
            "{prefix} {vx} {vy} {vz} fuse={} onground={}",
            field(entity, "Fuse", 80.)?,
            field(entity, "OnGround", 0.)?
        ),
        "falling_block" => {
            let block = falling_block(entity)?;
            ensure!(
                ["sand", "anvil", "chipped_anvil", "damaged_anvil"].contains(&block),
                "unsupported falling block {block}"
            );
            let block = if block.ends_with("anvil") {
                "anvil"
            } else {
                block
            };
            if modern {
                format!(
                    "{prefix} {block}{} {vx} {vy} {vz}",
                    if block == "anvil" {
                        format!(" facing={}", falling_facing(entity)?)
                    } else {
                        String::new()
                    }
                )
            } else {
                // The 1.12 driver's falling-block constructor adds this offset; 1.8 does not.
                if engine == Engine::Mc112CoreTnt {
                    y -= f64::from((1.0_f32 - 0.98_f32) / 2.0);
                }
                let prefix = format!("entity {kind} {x} {y} {z}");
                format!(
                    "{prefix} {vx} {vy} {vz} block={block} time={} facing={}",
                    field(entity, "Time", 1.)?,
                    falling_facing(entity)?
                )
            }
        }
        "minecart" | "chest_minecart" | "hopper_minecart" | "furnace_minecart" => {
            let yaw = match entity.nbt.get("Rotation") {
                Some(NbtValue::List(values)) if values.len() == 2 => number(&values[0])?,
                None => 0.,
                _ => bail!("invalid minecart Rotation"),
            };
            let reverse = field(entity, "FlippedRotation", 0.)?;
            let fuel = field(entity, "Fuel", 0.)?;
            let px = field(entity, "PushX", 0.)?;
            let pz = field(entity, "PushZ", 0.)?;
            let enabled = field(entity, "Enabled", 1.)?;
            let mut line = if modern {
                format!("{prefix} {vx} {vy} {vz} yrot={yaw} flipped={reverse} fuel={fuel} push={px},{pz} enabled={enabled} onground={}", field(entity, "OnGround", 0.)?)
            } else {
                format!("{prefix} {vx} {vy} {vz} yaw={yaw} reverse={reverse} fuel={fuel} pushx={px} pushz={pz} enabled={enabled} onground={}", field(entity, "OnGround", 0.)?)
            };
            if kind == "chest_minecart" || kind == "hopper_minecart" {
                line.push_str(&format!(" slots={}", slots(entity)?));
            }
            line
        }
        _ => bail!("unsupported entity {}", entity.id),
    };
    // 1.8, 1.12 and 1.15 discard falling blocks on tick 0 if Time == 0 and the block at their position differs.
    let time = field(
        entity,
        "Time",
        if engine == Engine::Mc263CoreTnt { 0. } else { 1. },
    )?;
    let fall = field(entity, "FallDistance", 0.)?;
    let hurt = field(
        entity,
        "HurtEntities",
        f64::from(u8::from(
            kind == "falling_block" && falling_block(entity)?.ends_with("anvil"),
        )),
    )?;
    let cancel = field(entity, "CancelDrop", 0.)?;
    if modern {
        line.push_str(&format!("\nfmdb_entity {time} {fall} {hurt} {cancel}"));
    } else {
        line.push_str(&format!(
            " fall_distance={fall} hurt={hurt} dontset={cancel}"
        ));
    }
    Ok(line)
}

pub(crate) fn transform(entities: &[Entity], transform: Transform) -> Result<Vec<Entity>> {
    if entities.is_empty() {
        return Ok(Vec::new());
    }
    if transform == Transform::IDENTITY {
        return Ok(entities.to_vec());
    }
    ensure!(
        transform.apply(Pos::new(0, 1, 0)) == Pos::new(0, 1, 0),
        "entities require an upright transformation"
    );
    let apply = |v: [f64; 3]| {
        transform.0.map(|row| {
            row.into_iter()
                .zip(v)
                .map(|(a, b)| f64::from(a) * b)
                .sum::<f64>()
        })
    };
    entities
        .iter()
        .map(|entity| {
            let mut out = entity.clone();
            let (x, y, z) = entity.position;
            let p = apply([x - 0.5, y - 0.5, z - 0.5]).map(|v| v + 0.5);
            out.position = (p[0], p[1], p[2]);
            out.nbt.insert(
                "Motion".into(),
                NbtValue::List(apply(motion(entity)?).map(NbtValue::Double).to_vec()),
            );
            let push = apply([field(entity, "PushX", 0.)?, 0., field(entity, "PushZ", 0.)?]);
            if entity.nbt.contains_key("PushX") {
                out.nbt.insert("PushX".into(), NbtValue::Double(push[0]));
            }
            if entity.nbt.contains_key("PushZ") {
                out.nbt.insert("PushZ".into(), NbtValue::Double(push[2]));
            }
            if transform != Transform::IDENTITY {
                if let Some(NbtValue::List(rotation)) = out.nbt.get_mut("Rotation") {
                    ensure!(rotation.len() == 2, "invalid entity Rotation");
                    let yaw = number(&rotation[0])?.to_radians();
                    let direction = apply([-yaw.sin(), 0., yaw.cos()]);
                    rotation[0] =
                        NbtValue::Float((-direction[0]).atan2(direction[2]).to_degrees() as f32);
                }
            }
            if let Some(NbtValue::Compound(state)) = out.nbt.get_mut("BlockState") {
                let key = if state.contains_key("properties") {
                    "properties"
                } else {
                    "Properties"
                };
                if let Some(NbtValue::Compound(properties)) = state.get_mut(key) {
                    if let Some(NbtValue::String(facing)) = properties.get_mut("facing") {
                        *facing = fmdb_core::transform::direction_name(
                            transform.apply(fmdb_core::transform::direction(facing)?),
                        )?
                        .into();
                    }
                }
            }
            Ok(out)
        })
        .collect()
}
