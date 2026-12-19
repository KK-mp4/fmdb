use fmdb_core::mcje::McjeVersionId;
use std::{collections::BTreeMap, sync::LazyLock};

pub(crate) const BLOCK_DATA: &str = include_str!("mcje-blocks.tsv");

pub(crate) struct BlockHistory {
    pub introduced: McjeVersionId,
    pub modeled_since: McjeVersionId,
}

pub(crate) fn block_history() -> &'static BTreeMap<&'static str, BlockHistory> {
    static HISTORY: LazyLock<BTreeMap<&str, BlockHistory>> = LazyLock::new(|| {
        BLOCK_DATA
            .lines()
            .filter(|line| !line.is_empty() && !line.starts_with('#'))
            .map(|line| {
                let mut fields = line.split('\t');
                let block = fields.next().unwrap();
                let introduced = McjeVersionId::parse(fields.next().expect("block introduction"))
                    .expect("registered block introduction release");
                let modeled_since = fields
                    .next()
                    .map(|id| McjeVersionId::parse(id).expect("registered block behavior release"))
                    .unwrap_or(introduced);
                assert!(
                    modeled_since >= introduced,
                    "invalid behavior floor for {block}"
                );
                (
                    block,
                    BlockHistory {
                        introduced,
                        modeled_since,
                    },
                )
            })
            .collect()
    });
    &HISTORY
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::engine::Engine;

    #[test]
    fn every_simulator_block_has_release_history() -> anyhow::Result<()> {
        let history = block_history();
        for engine in Engine::ALL {
            let model = engine.model()?;
            for block in model["blocks"].as_array().unwrap() {
                let block = block.as_str().unwrap();
                let name = if block == "*_glazed_terracotta" {
                    "orange_glazed_terracotta"
                } else {
                    block
                };
                assert!(history.contains_key(name), "{engine} block {block}");
            }
        }
        assert_eq!(history["note_block"].introduced.as_str(), "b1.2");
        assert_eq!(history["note_block"].modeled_since.as_str(), "1.13");
        Ok(())
    }
}
