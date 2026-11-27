pub mod mirror;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum MirrorMode {
    #[default]
    None,
    Vertical,
    Horizontal,
    Both,
    Diagonal,
    Central,
}
