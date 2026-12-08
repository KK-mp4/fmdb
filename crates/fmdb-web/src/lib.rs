#[cfg(target_arch = "wasm32")]
use wasm_bindgen::prelude::*;

/// The browser uses the same typed filter implementation as the native CLI.
#[cfg(target_arch = "wasm32")]
#[wasm_bindgen]
pub fn filter_ids(catalog_json: &str, filter: &str) -> Result<String, JsValue> {
    let result = (|| -> Result<String, String> {
        let mut catalog: fmdb_core::Catalog =
            serde_json::from_str(catalog_json).map_err(|e| e.to_string())?;
        if catalog.schema_version != fmdb_core::CATALOG_VERSION {
            return Err("Archive schema version is not supported by this client".into());
        }
        let predicate = fmdb_core::MachineFilter::parse(filter).map_err(|e| e.to_string())?;
        for machine in &mut catalog.machines {
            if machine.movement_mode_count == 0 && !machine.movement_modes.is_empty() {
                machine.direction_count = fmdb_core::direction_count(&machine.movement_modes);
                machine.movement_mode_count =
                    fmdb_core::movement_mode_count(&machine.movement_modes);
            }
        }
        serde_json::to_string(
            &catalog
                .machines
                .iter()
                .filter(|m| predicate.matches(m))
                .map(|m| m.id)
                .collect::<Vec<_>>(),
        )
        .map_err(|e| e.to_string())
    })();
    result.map_err(|e| JsValue::from_str(&e))
}
