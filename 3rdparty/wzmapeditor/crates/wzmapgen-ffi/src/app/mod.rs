pub mod map_io {
    pub(crate) fn strip_player_count_prefix(name: &str) -> &str {
        ["c-", "p-"]
            .into_iter()
            .find_map(|sep| {
                name.find(sep).and_then(|idx| {
                    (idx > 0 && name[..idx].chars().all(|c| c.is_ascii_digit()))
                        .then(|| &name[idx + sep.len()..])
                })
            })
            .unwrap_or(name)
    }
}
