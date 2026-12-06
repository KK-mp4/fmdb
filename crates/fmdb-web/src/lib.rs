#[cfg(target_arch = "wasm32")]
use wasm_bindgen::prelude::*;

/// The browser uses the same typed filter implementation as the native CLI.
#[cfg(target_arch = "wasm32")]
#[wasm_bindgen]
pub fn filter_ids(catalog_json: &str, filter: &str) -> Result<String, JsValue> {
    let result = (|| -> Result<String, String> {
        let catalog: fmdb_core::Catalog =
            serde_json::from_str(catalog_json).map_err(|e| e.to_string())?;
        if catalog.schema_version != fmdb_core::CATALOG_VERSION {
            return Err("Archive schema version is not supported by this client".into());
        }
        let predicate = fmdb_core::MachineFilter::parse(filter).map_err(|e| e.to_string())?;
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
