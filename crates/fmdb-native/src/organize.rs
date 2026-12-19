//! Catalog paths and reversible, non-overwriting moves of source/sidecar pairs.
use anyhow::{ensure, Context, Result};
use fmdb_core::{Designer, Machine};
use std::{
    fs,
    path::{Path, PathBuf},
};

const DIRECTIONS: [&str; 3] = ["unidirectional", "bidirectional", "multidirectional"];

fn designer_name(designer: &Designer) -> &str {
    [
        &designer.youtube_name,
        &designer.dc_name,
        &designer.mc_name,
        &designer.youtube_username,
        &designer.dc_username,
        &designer.mc_uuid,
    ]
    .into_iter()
    .filter_map(|name| name.as_deref())
    .map(str::trim)
    .find(|name| !name.is_empty())
    .unwrap_or("Unknown designer")
}

fn safe_title(title: &str) -> String {
    let title = title.replace("blocks/s", "blocks per s");
    let title: String = title
        .chars()
        .map(|c| {
            if c.is_control() || "<>:\"/\\|?*".contains(c) {
                '_'
            } else {
                c
            }
        })
        .collect();
    // Leave room for the ID and extension, even with Unicode author names.
    let mut length = 0;
    title
        .chars()
        .take_while(|c| {
            length += c.len_utf8().max(c.len_utf16());
            length <= 128
        })
        .collect::<String>()
        .trim_end_matches([' ', '.'])
        .to_owned()
}

pub(crate) fn destination(root: &Path, machine: &Machine) -> Result<PathBuf> {
    let version = machine.assumed_mcje_version_support.context("missing assumed version")?;
    let direction = match machine.direction_count {
        0 => anyhow::bail!("cannot organize a machine without movement directions"),
        1 => DIRECTIONS[0],
        2 => DIRECTIONS[1],
        _ => DIRECTIONS[2],
    };
    let authors = machine
        .designers
        .iter()
        .map(designer_name)
        .collect::<Vec<_>>()
        .join(", ");
    let authors = if authors.is_empty() {
        "Unknown designer"
    } else {
        &authors
    };
    let title = safe_title(&format!("{} by {authors}", machine.name));
    Ok(root.join(version.as_str()).join(direction).join(format!(
        "{title} [FM-{}].{}",
        machine.id, machine.original_format
    )))
}

fn contained(root: &Path, path: &Path) -> Result<()> {
    ensure!(
        path.parent()
            .context("source parent")?
            .canonicalize()?
            .starts_with(root),
        "source path escapes import directory: {}",
        path.display()
    );
    ensure!(
        !fs::symlink_metadata(path).is_ok_and(|m| m.file_type().is_symlink()),
        "source path is a symbolic link: {}",
        path.display()
    );
    Ok(())
}

fn move_file(from: &Path, to: &Path) -> Result<()> {
    // A hard link fails if the destination exists on both Windows and Unix.
    // Both files are under the same catalog root; never overwrite a collision.
    fs::hard_link(from, to).with_context(|| {
        format!(
            "move {} to {} (destination must not exist)",
            from.display(),
            to.display()
        )
    })?;
    if let Err(error) = fs::remove_file(from) {
        fs::remove_file(to).context("undo incomplete source move")?;
        return Err(error).context("remove old source path");
    }
    Ok(())
}

#[derive(Default)]
pub(crate) struct Moves(Vec<(PathBuf, PathBuf)>);

impl Moves {
    pub(crate) fn relocate(
        &mut self,
        root: &Path,
        from: &Path,
        to: &Path,
        sidecar: bool,
    ) -> Result<bool> {
        // Verify resolved parents before creating/moving any source files.
        contained(root, from)?;
        let folder = to.parent().context("catalog direction folder")?;
        let version_folder = folder.parent().context("catalog version folder")?;
        for directory in [version_folder, folder] {
            if !directory.exists() {
                fs::create_dir(directory)?;
            }
            ensure!(directory.canonicalize()?.starts_with(root), "catalog directory escapes import root");
        }
        contained(root, to)?;
        if from == to {
            return Ok(false);
        }
        let old_json = from.with_extension("json");
        let new_json = to.with_extension("json");
        ensure!(
            fs::symlink_metadata(to).is_err(),
            "destination already exists: {}",
            to.display()
        );
        ensure!(
            fs::symlink_metadata(&new_json).is_err(),
            "metadata destination already exists: {}",
            new_json.display()
        );
        if sidecar {
            contained(root, &old_json)?;
        }
        move_file(from, to)?;
        self.0.push((from.to_owned(), to.to_owned()));
        if sidecar {
            move_file(&old_json, &new_json)?;
            self.0.push((old_json, new_json));
        }
        Ok(true)
    }

    pub(crate) fn append(&mut self, other: &mut Self) {
        self.0.append(&mut other.0);
    }
    pub(crate) fn commit(&mut self) {
        self.0.clear();
    }
    pub(crate) fn rollback(&mut self) -> Result<()> {
        while let Some((from, to)) = self.0.last() {
            move_file(to, from).context("restore source after failed import")?;
            self.0.pop();
        }
        Ok(())
    }
}

impl Drop for Moves {
    fn drop(&mut self) {
        if let Err(error) = self.rollback() {
            eprintln!("could not restore catalog files: {error:#}");
        }
    }
}
