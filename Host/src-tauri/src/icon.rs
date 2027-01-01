//! The Canopy icon: a tree whose crown shows the state (Host ADR-006).
//!
//! It is drawn in code, so each display scaling gets its own sharp size. Lengths
//! are in a 32 x 32 square, y down.

/// Colour steps from wet (0) to critical (`STEPS - 1`).
pub const STEPS: u8 = 8;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Icon {
    /// Connected, with a moisture reading: its step from [`step`].
    Soil(u8),
    /// Connected, but without a valid %: only the crown's outline.
    NoReading,
    Disconnected,
    Fault,
}

/// The colour step of a moisture reading. Only at or below critical is it the last.
pub fn step(percent: u8, critical: u8) -> u8 {
    let last = STEPS - 1;
    if percent <= critical {
        return last;
    }
    let (above, range) = (100 - percent.min(100), 100 - critical.min(99));
    (u16::from(above) * u16::from(last) / u16::from(range)) as u8
}

type Rgb = [f32; 3];
const WET: Rgb = [31.0, 157.0, 77.0];
const MIDDLE: Rgb = [143.0, 191.0, 38.0];
const DRY: Rgb = [245.0, 196.0, 0.0];
const RED: Rgb = [217.0, 45.0, 32.0];
const GREY: Rgb = [139.0, 147.0, 141.0];
const TRUNK: Rgb = [154.0, 102.0, 54.0];
const WHITE: Rgb = [255.0; 3];

/// Green to yellow through a yellow-green: a direct mix turns muddy half way.
fn soil_colour(step: u8) -> Rgb {
    let t = 2.0 * f32::from(step.min(STEPS - 1)) / f32::from(STEPS - 1);
    let (a, b, t) = if t < 1.0 {
        (WET, MIDDLE, t)
    } else {
        (MIDDLE, DRY, t - 1.0)
    };
    std::array::from_fn(|i| a[i] + (b[i] - a[i]) * t)
}

/// How far outside the crown's edge a point is, negative inside: three lobes on a flat base.
fn crown(x: f32, y: f32) -> f32 {
    let lobe = |cx: f32, cy: f32, r: f32| (x - cx).hypot(y - cy) - r;
    // Between the side lobes, which reach down to the same line.
    let base = if (x - 16.0).abs() <= 6.83 {
        (y - 23.0).max(9.0 - y)
    } else {
        f32::MAX
    };
    lobe(9.17, 15.0, 8.0)
        .min(lobe(16.0, 9.85, 9.0))
        .min(lobe(22.83, 15.0, 8.0))
        .min(base)
}

/// Samples per pixel, each way.
const SAMPLES: u32 = 8;

/// The icon as `size` x `size` RGBA pixels, row by row. `size` should be even.
pub fn draw(icon: Icon, size: u32) -> Vec<u8> {
    let scale = size as f32 / 32.0;
    // The straight parts end on whole pixels, or they blur at 16 px.
    let snap = |v: f32| (v * scale).round() / scale;
    let half = |v: f32| (v * scale).round().max(1.0) / scale;
    let (trunk, mark) = (half(2.25), half(2.0));
    let (bar, dot) = ([snap(4.5), snap(14.0)], [snap(16.5), snap(20.5)]);

    let (fill, wood) = match icon {
        Icon::Soil(step) => (soil_colour(step), TRUNK),
        Icon::NoReading => (WET, TRUNK),
        Icon::Disconnected => (GREY, GREY),
        Icon::Fault => (RED, TRUNK),
    };
    let colour_at = |x: f32, y: f32| {
        let (from_middle, edge) = ((x - 16.0).abs(), crown(x, y));
        let within = |r: [f32; 2]| y >= r[0] && y < r[1];
        if icon == Icon::Fault && from_middle < mark && (within(bar) || within(dot)) {
            Some(WHITE)
        } else if edge < 0.0 {
            (icon != Icon::NoReading || edge > -3.2).then_some(fill)
        } else {
            (from_middle < trunk && y > 22.0).then_some(wood)
        }
    };

    let mut pixels = Vec::with_capacity((size * size * 4) as usize);
    for py in 0..size {
        for px in 0..size {
            let (mut sum, mut hits) = ([0.0; 3], 0.0);
            for s in 0..SAMPLES * SAMPLES {
                let at = |p: u32, s: u32| (p as f32 + (s as f32 + 0.5) / SAMPLES as f32) / scale;
                if let Some(c) = colour_at(at(px, s % SAMPLES), at(py, s / SAMPLES)) {
                    (0..3).for_each(|i| sum[i] += c[i]);
                    hits += 1.0;
                }
            }
            let rgb = sum.map(|v: f32| (v / f32::max(hits, 1.0)).round() as u8);
            pixels.extend(rgb);
            pixels.push((hits * 255.0 / (SAMPLES * SAMPLES) as f32).round() as u8);
        }
    }
    pixels
}

#[cfg(test)]
mod tests {
    use super::*;

    fn pixel(icon: Icon, size: u32, x: u32, y: u32) -> [u8; 4] {
        let at = ((y * size + x) * 4) as usize;
        draw(icon, size)[at..at + 4].try_into().unwrap()
    }

    #[test]
    fn only_critical_soil_gets_the_last_step() {
        assert_eq!(step(100, 55), 0);
        assert_eq!(step(56, 55), 6);
        assert_eq!(step(55, 55), 7);
        assert_eq!(step(0, 55), 7);
        // The ends of the critical level's range.
        assert_eq!((step(96, 95), step(95, 95)), (5, 7));
        assert_eq!((step(6, 5), step(5, 5)), (6, 7));
        // Never greener as the soil dries.
        for critical in 5..=95 {
            assert!((0..100).all(|p| step(p, critical) >= step(p + 1, critical)));
        }
    }

    #[test]
    fn each_state_looks_different_at_every_tray_size() {
        let mut icons: Vec<_> = (0..STEPS).map(Icon::Soil).collect();
        icons.extend([Icon::NoReading, Icon::Disconnected, Icon::Fault]);
        for size in [16, 20, 24, 32] {
            let drawn: Vec<_> = icons.iter().map(|&i| draw(i, size)).collect();
            for (n, a) in drawn.iter().enumerate() {
                assert_eq!(a.len(), (size * size * 4) as usize);
                assert!(drawn[n + 1..].iter().all(|b| a != b));
            }
        }
    }

    #[test]
    fn the_states_are_drawn_as_chosen() {
        assert_eq!(pixel(Icon::Soil(0), 16, 4, 8), [31, 157, 77, 255]);
        assert_eq!(pixel(Icon::Soil(7), 16, 4, 8), [245, 196, 0, 255]);
        assert_eq!(pixel(Icon::Fault, 16, 4, 8), [217, 45, 32, 255]);
        // The "!" and the trunk are sharp.
        assert_eq!(pixel(Icon::Fault, 16, 8, 4), [255; 4]);
        assert_eq!(pixel(Icon::Soil(0), 16, 7, 14), [154, 102, 54, 255]);
        // The outline is empty inside; the corners always are.
        assert_eq!(pixel(Icon::NoReading, 16, 8, 6)[3], 0);
        assert_eq!(pixel(Icon::Soil(0), 16, 0, 0)[3], 0);
    }

    /// Not a check: writes the app's icon files. Run it after changing the drawing:
    /// `cargo test -p canopy-app -- --ignored write_the_icon_files`
    #[test]
    #[ignore = "writes icons/"]
    fn write_the_icon_files() {
        use std::{fs::File, path::Path};
        let image = |size| ico::IconImage::from_rgba_data(size, size, draw(Icon::Soil(0), size));
        let create = |name: &str| {
            let folder = Path::new(env!("CARGO_MANIFEST_DIR")).join("icons");
            File::create(folder.join(name)).unwrap()
        };
        for (name, size) in [("32x32.png", 32), ("128x128.png", 128), ("icon.png", 512)] {
            image(size).write_png(create(name)).unwrap();
        }
        let mut icon = ico::IconDir::new(ico::ResourceType::Icon);
        for size in [16, 20, 24, 32, 48, 256] {
            icon.add_entry(ico::IconDirEntry::encode(&image(size)).unwrap());
        }
        icon.write(create("icon.ico")).unwrap();
    }
}
