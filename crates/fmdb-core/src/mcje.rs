use serde::{de, Deserialize, Deserializer, Serialize};
use std::{cmp::Ordering, sync::LazyLock};

pub const RELEASE_DATA: &str = include_str!("mcje-releases.tsv");

/// Public release identity. Ordering comes from the registry, including for late insertions.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize)]
#[serde(transparent)]
pub struct McjeVersionId(&'static str);

impl McjeVersionId {
    pub const BETA_1_5: Self = Self("b1.5");

    pub fn parse(value: &str) -> Option<Self> {
        let value = value.trim_end_matches('+');
        releases()
            .iter()
            .find(|release| release.id.0 == value || release.name == value)
            .map(|release| release.id)
    }

    pub const fn as_str(self) -> &'static str {
        self.0
    }

    pub fn release(self) -> &'static McjeRelease {
        releases()
            .iter()
            .find(|release| release.id == self)
            .expect("registered Minecraft release")
    }
}

impl Ord for McjeVersionId {
    fn cmp(&self, other: &Self) -> Ordering {
        self.release()
            .release_order
            .cmp(&other.release().release_order)
    }
}

impl PartialOrd for McjeVersionId {
    fn partial_cmp(&self, other: &Self) -> Option<Ordering> {
        Some(self.cmp(other))
    }
}

impl<'de> Deserialize<'de> for McjeVersionId {
    fn deserialize<D: Deserializer<'de>>(deserializer: D) -> Result<Self, D::Error> {
        let value = String::deserialize(deserializer)?;
        Self::parse(&value)
            .ok_or_else(|| de::Error::custom(format!("unknown Minecraft Java release {value:?}")))
    }
}

#[derive(Debug, Clone, Serialize, PartialEq, Eq)]
pub struct McjeRelease {
    pub id: McjeVersionId,
    pub name: &'static str,
    pub release_date: &'static str,
    pub release_order: usize,
}

pub fn releases() -> &'static [McjeRelease] {
    static RELEASES: LazyLock<Vec<McjeRelease>> = LazyLock::new(|| {
        RELEASE_DATA
            .lines()
            .filter(|line| !line.is_empty() && !line.starts_with('#'))
            .enumerate()
            .map(|(release_order, line)| {
                let mut fields = line.split('\t');
                let id = fields.next().unwrap();
                McjeRelease {
                    id: McjeVersionId(id),
                    release_date: fields.next().expect("release date"),
                    name: fields.next().unwrap_or(id),
                    release_order,
                }
            })
            .collect()
    });
    &RELEASES
}

pub fn timeline_releases() -> &'static [McjeRelease] {
    &releases()[McjeVersionId::BETA_1_5.release().release_order..]
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::collections::HashSet;

    #[test]
    fn release_ids_and_order_include_beta_hotfixes_and_calendar_versions() {
        let id = |value| McjeVersionId::parse(value).unwrap();
        assert_eq!(timeline_releases().first().unwrap().id, id("Beta 1.5"));
        assert!(id("b1.5_02") < id("b1.6"));
        assert!(id("b1.8.1") < id("1.0.0"));
        assert!(id("1.9.4") < id("1.10"));
        assert!(id("1.21.11") < id("26.1"));
        assert_eq!(id("1.12.2").release().release_date, "2017-09-18");
        assert_eq!(id("26.4.1").release().release_date, "2026-12-17");
        assert_eq!(
            releases()
                .iter()
                .map(|release| release.id)
                .collect::<HashSet<_>>()
                .len(),
            releases().len()
        );
    }
}
