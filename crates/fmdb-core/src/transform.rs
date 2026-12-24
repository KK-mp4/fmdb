use crate::{Block, Pos};
use anyhow::{bail, Result};
use serde::{Deserialize, Serialize};

/// Column-vector convention: transformed_position = matrix * original_position.
#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Serialize, Deserialize)]
pub struct Transform(pub [[i32; 3]; 3]);

impl Transform {
    pub const IDENTITY: Self = Self([[1, 0, 0], [0, 1, 0], [0, 0, 1]]);
    pub fn apply(self, p: Pos) -> Pos {
        let v = p.components();
        let out = self.0.map(|r| r.iter().zip(v).map(|(a, b)| a * b).sum());
        Pos::new(out[0], out[1], out[2])
    }
    pub fn inverse(self) -> Self {
        Self(std::array::from_fn(|r| {
            std::array::from_fn(|c| self.0[c][r])
        }))
    }
    pub fn determinant(self) -> i32 {
        let m = self.0;
        m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
            - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
            + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0])
    }
}

/// Stable format v1: identity, lexicographically sorted rotations, R_i * mirror-X.
pub fn transformations() -> Vec<Transform> {
    let permutations = [
        [0, 1, 2],
        [0, 2, 1],
        [1, 0, 2],
        [1, 2, 0],
        [2, 0, 1],
        [2, 1, 0],
    ];
    let mut rotations = Vec::new();
    for perm in permutations {
        for bits in 0..8 {
            let mut m = [[0; 3]; 3];
            for r in 0..3 {
                m[r][perm[r]] = if bits & (1 << r) == 0 { 1 } else { -1 };
            }
            let t = Transform(m);
            if t.determinant() == 1 && t != Transform::IDENTITY {
                rotations.push(t);
            }
        }
    }
    rotations.sort();
    rotations.insert(0, Transform::IDENTITY);
    let mirrors: Vec<_> = rotations
        .iter()
        .map(|t| {
            let mut m = t.0;
            for row in &mut m {
                row[0] *= -1;
            }
            Transform(m)
        })
        .collect();
    rotations.extend(mirrors);
    rotations
}

pub fn direction(name: &str) -> Result<Pos> {
    Ok(match name {
        "down" => Pos::new(0, -1, 0),
        "up" => Pos::new(0, 1, 0),
        "north" => Pos::new(0, 0, -1),
        "south" => Pos::new(0, 0, 1),
        "west" => Pos::new(-1, 0, 0),
        "east" => Pos::new(1, 0, 0),
        _ => bail!("unknown facing {name}"),
    })
}

pub fn direction_name(p: Pos) -> Result<&'static str> {
    Ok(match p.components() {
        [0, -1, 0] => "down",
        [0, 1, 0] => "up",
        [0, 0, -1] => "north",
        [0, 0, 1] => "south",
        [-1, 0, 0] => "west",
        [1, 0, 0] => "east",
        _ => bail!("not an axis direction: {p:?}"),
    })
}

/// Horizontal mechanisms reject unrepresentable sideways states. Trapdoors can
/// also reverse their top/bottom half when Y reverses. Invalid orientations are
/// incompatible, never approximations to another state.
pub fn transform_block(block: &Block, t: Transform) -> Result<Block> {
    let mut out = block.clone();
    out.pos = t.apply(block.pos);
    let upright_only = block.name.contains("rail")
        || block.name.ends_with("fence_gate")
        || block.name.ends_with("_wall")
        || block.name.ends_with("_glazed_terracotta")
        || block.name.ends_with("anvil")
        || block.name == "minecraft:note_block";
    if upright_only && t.apply(Pos::new(0, 1, 0)) != Pos::new(0, 1, 0) {
        bail!("{} has no equivalent state in this orientation", block.name);
    }
    if block.name.ends_with("_wall") {
        for side in ["north", "east", "south", "west"] {
            out.properties.remove(side);
        }
        for side in ["north", "east", "south", "west"] {
            if let Some(height) = block.properties.get(side) {
                let rotated = direction_name(t.apply(direction(side)?))?;
                out.properties.insert(rotated.into(), height.clone());
            }
        }
    }
    if block.name.ends_with("trapdoor") {
        let up = t.apply(Pos::new(0, 1, 0));
        if up.y.abs() != 1 {
            bail!("trapdoor has no equivalent sideways state");
        }
        if up.y < 0 {
            if let Some(half) = out.properties.get_mut("half") {
                *half = if half == "top" { "bottom" } else { "top" }.into();
            }
        }
    }
    if let Some(facing) = out.properties.get_mut("facing") {
        *facing = direction_name(t.apply(direction(facing)?))?.to_owned();
    }
    if let Some(axis) = out.properties.get_mut("axis") {
        let vector = match axis.as_str() {
            "x" => Pos::new(1, 0, 0),
            "y" => Pos::new(0, 1, 0),
            _ => Pos::new(0, 0, 1),
        };
        let v = t.apply(vector);
        *axis = if v.x != 0 {
            "x"
        } else if v.y != 0 {
            "y"
        } else {
            "z"
        }
        .to_owned();
    }
    if let Some(shape) = out.properties.get_mut("shape") {
        let map =
            |s: &str| -> Result<String> { Ok(direction_name(t.apply(direction(s)?))?.to_owned()) };
        *shape = if let Some(s) = shape.strip_prefix("ascending_") {
            format!("ascending_{}", map(s)?)
        } else {
            let ends = shape.split('_').map(map).collect::<Result<Vec<_>>>()?;
            if ends.len() != 2 {
                bail!("unsupported rail shape {shape}");
            }
            let has = |s: &str| ends.iter().any(|x| x == s);
            if has("north") && has("south") {
                "north_south".to_owned()
            } else if has("east") && has("west") {
                "east_west".to_owned()
            } else if has("south") && has("east") {
                "south_east".to_owned()
            } else if has("south") && has("west") {
                "south_west".to_owned()
            } else if has("north") && has("west") {
                "north_west".to_owned()
            } else if has("north") && has("east") {
                "north_east".to_owned()
            } else {
                bail!("invalid transformed rail shape");
            }
        };
    }
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn state_families_reject_sideways_orientations_and_flip_trapdoor_halves() {
        let sideways = Transform([[1, 0, 0], [0, 0, 1], [0, 1, 0]]);
        let flip_y = Transform([[1, 0, 0], [0, -1, 0], [0, 0, 1]]);
        let mut block = Block {
            pos: Pos::new(1, 2, 3),
            name: "minecraft:iron_trapdoor".into(),
            properties: Default::default(),
        };
        block.properties.insert("facing".into(), "north".into());
        block.properties.insert("half".into(), "bottom".into());
        assert!(transform_block(&block, sideways).is_err());
        let flipped = transform_block(&block, flip_y).unwrap();
        assert_eq!(flipped.properties["half"], "top");
        assert_eq!(flipped.pos, Pos::new(1, -2, 3));
        block.name = "minecraft:white_glazed_terracotta".into();
        assert!(transform_block(&block, sideways).is_err());
        block.name = "minecraft:rail".into();
        assert!(transform_block(&block, flip_y).is_err());
    }
    #[test]
    fn walls_rotate_and_mirror_their_connections() {
        let wall = Block {
            pos: Pos::default(),
            name: "minecraft:cobblestone_wall".into(),
            properties: [
                ("north".into(), "low".into()),
                ("east".into(), "tall".into()),
                ("up".into(), "true".into()),
            ]
            .into(),
        };
        let rotation = Transform([[0, 0, -1], [0, 1, 0], [1, 0, 0]]);
        let rotated = transform_block(&wall, rotation).unwrap();
        assert_eq!(rotated.properties["east"], "low");
        assert_eq!(rotated.properties["south"], "tall");
        assert_eq!(rotated.properties["up"], "true");
        let mirror = Transform([[-1, 0, 0], [0, 1, 0], [0, 0, 1]]);
        let mirrored = transform_block(&rotated, mirror).unwrap();
        assert_eq!(mirrored.properties["west"], "low");
        assert!(!mirrored.properties.contains_key("east"));
    }
    #[test]
    fn group_and_bit_order_are_stable() {
        let ts = transformations();
        assert_eq!(ts.len(), 48);
        assert_eq!(ts[0], Transform::IDENTITY);
        assert_eq!(ts[24], Transform([[-1, 0, 0], [0, 1, 0], [0, 0, 1]]));
        let unique: std::collections::BTreeSet<_> = ts.iter().collect();
        assert_eq!(unique.len(), 48);
        for (i, t) in ts.iter().enumerate() {
            assert_eq!(t.determinant(), if i < 24 { 1 } else { -1 });
            assert_eq!(
                t.inverse().apply(t.apply(Pos::new(-7, 11, 3))),
                Pos::new(-7, 11, 3)
            );
        }
    }
}
