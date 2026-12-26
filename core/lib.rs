//! CIRNET DevKit core library: modular, configuration-driven development management.

pub mod knowledge;
pub mod planning;
pub mod quality;

/// Stable imports for existing library consumers.
pub mod management {
    pub use crate::planning::{catalog as planning, queries, readiness};
    pub use crate::quality;
    pub use crate::shared::git as snapshot;
}
pub mod shared;
