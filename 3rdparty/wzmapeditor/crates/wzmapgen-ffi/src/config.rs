#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default)]
pub enum Tileset {
    #[default]
    Arizona,
    Urban,
    Rockies,
}

impl Tileset {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Arizona => "arizona",
            Self::Urban => "urban",
            Self::Rockies => "rockies",
        }
    }

    pub fn default_terrain_types(self) -> Vec<wz_maplib::TerrainType> {
        use wz_maplib::TerrainType;
        match self {
            Self::Arizona => vec![TerrainType::SandYellow, TerrainType::Sand, TerrainType::Bakedearth],
            Self::Urban => vec![TerrainType::Bakedearth, TerrainType::Bakedearth, TerrainType::Bakedearth],
            Self::Rockies => vec![TerrainType::Sand, TerrainType::Sand, TerrainType::Bakedearth],
        }
    }

    pub fn full_terrain_types(self) -> Vec<wz_maplib::TerrainType> {
        #[rustfmt::skip]
        let ids: &[u16] = match self {
            Self::Arizona => &[
                1, 0, 2, 2, 0, 2, 2, 2, 2, 1, 1, 1, 0, 7, 7, 7, 7, 7, 8, 6,
                4, 4, 6, 3, 3, 3, 2, 4, 1, 4, 7, 7, 7, 7, 4, 4, 2, 2, 2, 2,
                1, 4, 0, 4, 4, 8, 8, 2, 4, 4, 4, 4, 4, 4, 4, 9, 9, 6, 9, 6,
                4, 4, 9, 9, 9, 9, 9, 9, 9, 9, 9, 8, 4, 4, 4, 8, 5, 6, 2, 2,
                2, 2, 2, 2, 2, 2, 2, 2, 2, 0, 0, 0, 0, 0, 0, 0,
            ],
            Self::Urban => &[
                2, 2, 2, 2, 1, 2, 2, 1, 1, 1, 1, 1, 1, 7, 7, 7, 7, 7, 1, 8,
                4, 4, 0, 7, 7, 7, 7, 4, 4, 2, 4, 0, 2, 0, 0, 2, 4, 4, 0, 4,
                6, 2, 6, 6, 6, 6, 6, 6, 4, 6, 3, 4, 4, 2, 2, 9, 9, 9, 2, 4,
                2, 4, 9, 9, 9, 9, 9, 8, 8, 8, 8, 4, 2, 0, 4, 4, 2, 2, 2, 3,
                2, 2, 2, 2, 2, 2, 2, 2, 2, 0, 0, 0, 0, 0, 0, 0,
            ],
            Self::Rockies => &[
                0, 0, 2, 2, 2, 2, 2, 2, 1, 8, 11, 2, 11, 6, 7, 7, 7, 7, 8, 6,
                1, 2, 6, 11, 11, 0, 11, 1, 1, 8, 8, 7, 7, 7, 0, 0, 1, 6, 0, 4,
                5, 11, 8, 5, 8, 8, 8, 11, 11, 1, 1, 1, 1, 1, 8, 9, 9, 5, 2, 6,
                6, 8, 9, 8, 10, 10, 11, 11, 8, 8, 10, 8, 1, 10, 0, 10, 8, 8, 8, 6,
                2, 2, 2, 2, 2, 2, 2, 2, 2, 0,
            ],
        };
        ids.iter().copied().map(wz_maplib::TerrainType::from).collect()
    }
}
