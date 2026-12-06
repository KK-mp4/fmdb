use eframe::egui::{
    self, Color32, FontFamily, FontId, Margin, RichText, Sense, Stroke, TextStyle, Vec2,
};
use fmdb_core::{Catalog, Machine, MachineFilter, CATALOG_VERSION};
use std::{cell::RefCell, collections::BTreeSet, time::Duration};
use wasm_bindgen::prelude::*;

const BG: Color32 = Color32::from_rgb(11, 17, 24);
const PANEL: Color32 = Color32::from_rgb(19, 28, 38);
const BORDER: Color32 = Color32::from_rgb(40, 55, 70);
const MUTED: Color32 = Color32::from_rgb(149, 169, 186);
const ACCENT: Color32 = Color32::from_rgb(129, 229, 176);

#[wasm_bindgen(js_namespace=fmdbBridge)]
extern "C" {
    #[wasm_bindgen(js_name=getRoute)]
    fn get_route() -> String;
    #[wasm_bindgen(js_name=navigate)]
    fn navigate(id: &str);
    #[wasm_bindgen(js_name=setViewer)]
    fn set_viewer(id: &str, url: &str, x: f32, y: f32, width: f32, height: f32);
    #[wasm_bindgen(js_name=hideViewer)]
    fn hide_viewer();
    #[wasm_bindgen(js_name=viewerStatus)]
    fn viewer_status() -> String;
    #[wasm_bindgen(js_name=download)]
    fn download(url: &str, filename: &str);
    #[wasm_bindgen(js_name=formatDate)]
    fn format_date(timestamp: f64) -> String;
    #[wasm_bindgen(js_name=publishState)]
    fn publish_state(ids: &str, error: &str, route: &str);
}

thread_local! {static RUNNER:RefCell<Option<eframe::WebRunner>>=const{RefCell::new(None)};}

#[wasm_bindgen]
pub async fn start(
    canvas: web_sys::HtmlCanvasElement,
    catalog_json: String,
) -> Result<(), JsValue> {
    let catalog: Catalog =
        serde_json::from_str(&catalog_json).map_err(|e| JsValue::from_str(&e.to_string()))?;
    if catalog.schema_version != CATALOG_VERSION {
        return Err(JsValue::from_str(
            "Archive schema version is not supported by this client",
        ));
    }
    let runner = eframe::WebRunner::new();
    runner
        .start(
            canvas,
            eframe::WebOptions::default(),
            Box::new(move |cc| {
                configure(&cc.egui_ctx);
                egui_extras::install_image_loaders(&cc.egui_ctx);
                Ok(Box::new(App::new(catalog)))
            }),
        )
        .await?;
    RUNNER.with(|slot| *slot.borrow_mut() = Some(runner));
    Ok(())
}

#[wasm_bindgen]
pub fn filter_ids(catalog_json: &str, filter: &str) -> Result<String, JsValue> {
    let result = (|| -> Result<String, String> {
        let catalog: Catalog = serde_json::from_str(catalog_json).map_err(|e| e.to_string())?;
        let predicate = MachineFilter::parse(filter).map_err(|e| e.to_string())?;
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

fn configure(ctx: &egui::Context) {
    ctx.set_theme(egui::Theme::Dark);
    let mut style = (*ctx.style()).clone();
    style.visuals = egui::Visuals::dark();
    style.visuals.panel_fill = BG;
    style.visuals.window_fill = PANEL;
    style.visuals.override_text_color = Some(Color32::from_rgb(230, 237, 241));
    style.visuals.widgets.noninteractive.bg_stroke = Stroke::new(1.0, BORDER);
    style.visuals.widgets.inactive.bg_fill = Color32::from_rgb(29, 43, 56);
    style.visuals.widgets.hovered.bg_fill = Color32::from_rgb(42, 64, 76);
    style.visuals.selection.bg_fill = Color32::from_rgb(37, 93, 78);
    style.visuals.hyperlink_color = ACCENT;
    style.spacing.item_spacing = Vec2::new(12.0, 10.0);
    style.spacing.button_padding = Vec2::new(14.0, 9.0);
    style
        .text_styles
        .insert(TextStyle::Body, FontId::new(16.0, FontFamily::Proportional));
    style.text_styles.insert(
        TextStyle::Button,
        FontId::new(15.0, FontFamily::Proportional),
    );
    style.text_styles.insert(
        TextStyle::Small,
        FontId::new(14.0, FontFamily::Proportional),
    );
    style.text_styles.insert(
        TextStyle::Heading,
        FontId::new(30.0, FontFamily::Proportional),
    );
    style.text_styles.insert(
        TextStyle::Monospace,
        FontId::new(14.0, FontFamily::Monospace),
    );
    ctx.set_style(style);
}

struct App {
    catalog: Catalog,
    filter: String,
    filter_error: String,
    visible: Vec<usize>,
    page: usize,
    version: String,
    format: String,
}
impl App {
    fn new(catalog: Catalog) -> Self {
        let visible = (0..catalog.machines.len()).collect();
        Self {
            catalog,
            filter: "{}".into(),
            filter_error: String::new(),
            visible,
            page: 0,
            version: String::new(),
            format: "litematic".into(),
        }
    }
    fn apply_filter(&mut self) {
        match MachineFilter::parse(&self.filter) {
            Ok(filter) => {
                self.visible = self
                    .catalog
                    .machines
                    .iter()
                    .enumerate()
                    .filter(|(_, m)| filter.matches(m))
                    .map(|(i, _)| i)
                    .collect();
                self.filter_error.clear();
                self.page = 0;
            }
            Err(error) => self.filter_error = error.to_string(),
        }
    }
    fn header(&self, ctx: &egui::Context) {
        egui::TopBottomPanel::top("masthead")
            .frame(
                egui::Frame::new()
                    .fill(PANEL)
                    .inner_margin(Margin::symmetric(24, 18)),
            )
            .show(ctx, |ui| {
                ui.horizontal(|ui| {
                    let (rect, _) = ui.allocate_exact_size(Vec2::splat(32.0), Sense::hover());
                    let painter = ui.painter();
                    painter.rect_filled(rect, 3, ACCENT);
                    painter.rect_filled(
                        egui::Rect::from_min_size(
                            rect.min + Vec2::new(6.0, 6.0),
                            Vec2::new(8.0, 20.0),
                        ),
                        0,
                        BG,
                    );
                    painter.rect_filled(
                        egui::Rect::from_min_size(
                            rect.min + Vec2::new(14.0, 6.0),
                            Vec2::new(13.0, 7.0),
                        ),
                        0,
                        BG,
                    );
                    if ui
                        .add(
                            egui::Button::new(
                                RichText::new("Flying Machine DB").size(22.0).strong(),
                            )
                            .frame(false),
                        )
                        .clicked()
                    {
                        navigate("");
                    }
                    if ui.available_width() > 300.0 {
                        ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                            ui.label(
                                RichText::new("JAVA EDITION  /  GITOPS ARCHIVE")
                                    .size(13.0)
                                    .color(MUTED),
                            );
                        });
                    }
                });
            });
    }
    fn home(&mut self, ui: &mut egui::Ui) {
        hide_viewer();
        ui.add_space(12.0);
        ui.label(RichText::new("A collection in motion.").size(38.0).strong());
        ui.label(
            RichText::new(
                "Explore flying machines with verified movement in Minecraft Java 1.12.2.",
            )
            .color(MUTED),
        );
        ui.add_space(14.0);
        egui::Frame::new().fill(PANEL).stroke(Stroke::new(1.0,BORDER)).corner_radius(8).inner_margin(18).show(ui,|ui|{
            ui.label(RichText::new("FILTER THE ARCHIVE").size(13.0).strong().color(ACCENT));
            let shortcut=ui.input_mut(|i|i.consume_key(egui::Modifiers::COMMAND,egui::Key::Enter));
            let response=ui.add(egui::TextEdit::multiline(&mut self.filter).code_editor().desired_width(ui.available_width()).desired_rows(3).hint_text("{ block_count: { lte: 32 } }"));
            let shortcut=response.has_focus()&&shortcut;
            ui.horizontal_wrapped(|ui|{
                if ui.button(RichText::new("Apply filter").color(ACCENT)).clicked()||shortcut{self.apply_filter();}
                if ui.button("Reset").clicked(){self.filter="{}".into();self.apply_filter();}
                ui.label(RichText::new("Try:").color(MUTED));
                if ui.small_button("Fast engines").clicked(){self.filter="{ movement_modes: { some: { cycle_gt: { lte: 16 } } } }".into();self.apply_filter();}
                if ui.small_button("Slime free").clicked(){self.filter="{ block_palette: { none: { block: { eq: \"minecraft:slime_block\" } } } }".into();self.apply_filter();}
            });
            if !self.filter_error.is_empty(){ui.colored_label(Color32::from_rgb(255,156,145),&self.filter_error);}
            ui.collapsing("Filter syntax",|ui|{
                ui.label("Combine fields with and, or, and not. Numbers: eq, ne, in, lt, lte, gt, gte. Text: eq, ne, in, contains, starts_with. Unknown values: is_null.");
                ui.label("Authors, movement_modes, and block_palette accept some, none, and every. Transformation masks accept has_all and has_any.");
                ui.monospace("{ authors: { some: { dc_username: { eq: \"skyepk\" } } } }");
            });
        });
        ui.add_space(14.0);
        ui.horizontal(|ui| {
            ui.label(
                RichText::new(format!("{} machines", self.visible.len()))
                    .size(20.0)
                    .strong(),
            );
            ui.label(
                RichText::new("Normalized schematics · stable archive IDs")
                    .size(14.0)
                    .color(MUTED),
            );
        });
        ui.add_space(8.0);
        if self.visible.is_empty() {
            ui.add_space(32.0);
            ui.heading(if self.catalog.machines.is_empty() {
                "The archive is ready for its first machine."
            } else {
                "No machines match this filter."
            });
            ui.label(if self.catalog.machines.is_empty() {
                "Contribute a schematic and metadata through a pull request."
            } else {
                "Reset the filter or broaden its conditions."
            });
            return;
        }
        let columns = ((ui.available_width() + 16.0) / 320.0)
            .floor()
            .clamp(1.0, 4.0) as usize;
        let width = (ui.available_width() - 16.0 * (columns - 1) as f32) / columns as f32;
        let begin = self.page * 24;
        let end = (begin + 24).min(self.visible.len());
        let mut selected = None;
        egui::Grid::new("machine-grid")
            .num_columns(columns)
            .spacing(Vec2::splat(16.0))
            .show(ui, |ui| {
                for (position, &index) in self.visible[begin..end].iter().enumerate() {
                    let machine = &self.catalog.machines[index];
                    egui::Frame::new()
                        .fill(PANEL)
                        .stroke(Stroke::new(1.0, BORDER))
                        .corner_radius(8)
                        .inner_margin(14)
                        .show(ui, |ui| {
                            ui.with_layout(egui::Layout::top_down(egui::Align::Min), |ui| {
                                ui.set_width(width - 28.0);
                                if ui
                                    .add(
                                        egui::Image::from_uri(image_url(&machine.thumbnail_url))
                                            .fit_to_exact_size(Vec2::new(
                                                width - 28.0,
                                                (width - 28.0) * 0.75,
                                            ))
                                            .corner_radius(5)
                                            .sense(Sense::click()),
                                    )
                                    .clicked()
                                {
                                    selected = Some(machine.id);
                                }
                                ui.label(
                                    RichText::new(format!("FM / {:04}", machine.id))
                                        .size(12.0)
                                        .color(ACCENT),
                                );
                                ui.add(
                                    egui::Label::new(
                                        RichText::new(&machine.name).size(18.0).strong(),
                                    )
                                    .truncate(),
                                )
                                .on_hover_text(&machine.name);
                                let authors = machine
                                    .authors
                                    .iter()
                                    .map(|a| a.dc_username.as_str())
                                    .collect::<Vec<_>>()
                                    .join(", ");
                                ui.add(
                                    egui::Label::new(
                                        RichText::new(if authors.is_empty() {
                                            "Unknown author"
                                        } else {
                                            &authors
                                        })
                                        .color(MUTED),
                                    )
                                    .truncate(),
                                );
                                ui.separator();
                                ui.horizontal(|ui| {
                                    ui.label(format!("{} blocks", machine.block_count));
                                    ui.label(
                                        RichText::new(format!(
                                            "{} × {} × {}",
                                            machine.size_x, machine.size_y, machine.size_z
                                        ))
                                        .color(MUTED),
                                    );
                                });
                                let fastest = machine
                                    .movement_modes
                                    .iter()
                                    .map(|m| m.cycle_gt)
                                    .min()
                                    .unwrap_or(0);
                                ui.label(
                                    RichText::new(format!(
                                        "{fastest} gt cycle   ·   {} movement modes",
                                        machine.movement_modes.len()
                                    ))
                                    .size(14.0)
                                    .color(ACCENT),
                                );
                                if ui
                                    .add_sized(
                                        [width - 28.0, 36.0],
                                        egui::Button::new("Open machine"),
                                    )
                                    .clicked()
                                {
                                    selected = Some(machine.id);
                                }
                            });
                        });
                    if (position + 1) % columns == 0 {
                        ui.end_row();
                    }
                }
            });
        if let Some(id) = selected {
            navigate(&id.to_string());
        }
        if self.visible.len() > 24 {
            ui.add_space(16.0);
            ui.horizontal(|ui| {
                if ui
                    .add_enabled(self.page > 0, egui::Button::new("Previous"))
                    .clicked()
                {
                    self.page -= 1;
                }
                ui.label(format!(
                    "Page {} of {}",
                    self.page + 1,
                    self.visible.len().div_ceil(24)
                ));
                if ui
                    .add_enabled(end < self.visible.len(), egui::Button::new("Next"))
                    .clicked()
                {
                    self.page += 1;
                }
            });
        }
    }
    fn statistics(ui: &mut egui::Ui, machine: &Machine) {
        ui.label(
            RichText::new("MACHINE DETAILS")
                .size(13.0)
                .color(ACCENT)
                .strong(),
        );
        egui::Grid::new("statistics")
            .striped(true)
            .spacing([16.0, 12.0])
            .show(ui, |ui| {
                for (label, value) in [
                    ("Archive ID", format!("#{}", machine.id)),
                    ("Blocks", machine.block_count.to_string()),
                    (
                        "Dimensions",
                        format!(
                            "{} × {} × {}",
                            machine.size_x, machine.size_y, machine.size_z
                        ),
                    ),
                    (
                        "Created",
                        machine
                            .creation_date
                            .map(|t| format_date(t as f64))
                            .unwrap_or_else(|| "Unknown".into()),
                    ),
                    ("Original format", machine.original_format.clone()),
                    (
                        "Source data version",
                        machine
                            .source_data_version
                            .map(|v| v.to_string())
                            .unwrap_or_else(|| "Unknown".into()),
                    ),
                    (
                        "Movement verified",
                        format!("Java {}", machine.simulation_version),
                    ),
                ] {
                    ui.label(RichText::new(label).color(MUTED));
                    ui.label(value);
                    ui.end_row();
                }
            });
        ui.add_space(12.0);
        ui.label(RichText::new("AUTHORS").size(13.0).color(ACCENT).strong());
        if machine.authors.is_empty() {
            ui.label("Unknown");
        }
        for author in &machine.authors {
            ui.horizontal(|ui| {
                if let Some(url) = &author.avatar_url {
                    ui.add(
                        egui::Image::from_uri(image_url(url)).fit_to_exact_size(Vec2::splat(30.0)),
                    );
                }
                ui.label(RichText::new(&author.dc_username).strong());
            });
            for value in [&author.dc_name, &author.mc_name, &author.mc_uuid]
                .into_iter()
                .flatten()
            {
                ui.label(value);
            }
        }
        if let Some(url) = &machine.source_url {
            ui.hyperlink_to("Original public source", url);
        }
        ui.add_space(12.0);
        ui.label(
            RichText::new("MOVEMENT MODES")
                .size(13.0)
                .color(ACCENT)
                .strong(),
        );
        for (mode_index, mode) in machine.movement_modes.iter().enumerate() {
            egui::Frame::new()
                .fill(BG)
                .corner_radius(5)
                .inner_margin(12)
                .show(ui, |ui| {
                    ui.label(
                        RichText::new(format!(
                            "({:+}, {:+}, {:+})  /  {} gt",
                            mode.x, mode.y, mode.z, mode.cycle_gt
                        ))
                        .monospace()
                        .color(ACCENT),
                    );
                    let speed = ((mode.x as f64).powi(2)
                        + (mode.y as f64).powi(2)
                        + (mode.z as f64).powi(2))
                    .sqrt()
                        * 20.0
                        / mode.cycle_gt as f64;
                    ui.label(format!("{speed:.3} blocks/s at 20 TPS"));
                    ui.label(format!(
                        "{} / 48 transformations",
                        mode.transformation_mask.count_ones()
                    ));
                    ui.collapsing(format!("Transformation mask {mode_index}"), |ui| {
                        ui.monospace(format!("0x{:012x}", mode.transformation_mask));
                        for (index, t) in fmdb_core::transform::transformations().iter().enumerate()
                        {
                            ui.label(
                                RichText::new(format!(
                                    "{} {:02}: {:?}",
                                    if (mode.transformation_mask & (1_u64 << index)) != 0 {
                                        "Yes"
                                    } else {
                                        "No "
                                    },
                                    index,
                                    t.0
                                ))
                                .monospace()
                                .size(12.0),
                            );
                        }
                    });
                });
        }
        ui.add_space(12.0);
        ui.label(
            RichText::new("NORMALIZED BLOCK PALETTE")
                .size(13.0)
                .color(ACCENT)
                .strong(),
        );
        egui::Grid::new("palette").striped(true).show(ui, |ui| {
            for entry in &machine.block_palette {
                ui.label(entry.count.to_string());
                ui.label(entry.block.trim_start_matches("minecraft:"));
                ui.end_row();
            }
        });
        ui.collapsing("Original file", |ui| {
            ui.label(&machine.original_filename);
            ui.label(
                RichText::new(&machine.original_sha256)
                    .monospace()
                    .size(12.0),
            );
        });
    }
    fn viewer(&mut self, ui: &mut egui::Ui, machine: &Machine) {
        let height = if ui.available_width() < 500.0 {
            360.0
        } else {
            520.0
        };
        let (rect, _) = ui.allocate_exact_size(
            Vec2::new(ui.available_width().max(1.0), height),
            Sense::hover(),
        );
        ui.painter()
            .rect_filled(rect, 8, Color32::from_rgb(17, 24, 32));
        set_viewer(
            &machine.id.to_string(),
            &machine.viewer_url,
            rect.left(),
            rect.top(),
            rect.width(),
            rect.height(),
        );
        ui.horizontal_wrapped(|ui| {
            ui.label(
                RichText::new("NORMALIZED SCHEMATIC")
                    .size(12.0)
                    .color(ACCENT),
            );
            ui.label(
                RichText::new("Drag to orbit · scroll to zoom")
                    .size(14.0)
                    .color(MUTED),
            );
        });
        let status = viewer_status();
        if !status.is_empty() {
            ui.label(RichText::new(status).color(MUTED));
        }
        ui.add_space(12.0);
        ui.heading("Export machine");
        let versions: BTreeSet<_> = machine
            .exports
            .iter()
            .map(|c| c.mc_version.as_str())
            .collect();
        if !versions.contains(self.version.as_str()) {
            self.version = machine
                .exports
                .first()
                .map(|c| c.mc_version.clone())
                .unwrap_or_default();
        }
        ui.horizontal_wrapped(|ui| {
            egui::ComboBox::from_id_salt("export-version")
                .selected_text(format!("Java {}", self.version))
                .show_ui(ui, |ui| {
                    for &version in &versions {
                        ui.selectable_value(
                            &mut self.version,
                            version.to_owned(),
                            format!("Java {version}"),
                        );
                    }
                });
            let formats: BTreeSet<_> = machine
                .exports
                .iter()
                .filter(|c| c.mc_version == self.version)
                .map(|c| c.format.as_str())
                .collect();
            if !formats.contains(self.format.as_str()) {
                self.format = formats.first().copied().unwrap_or("").into();
            }
            egui::ComboBox::from_id_salt("export-format")
                .selected_text(format!(".{}", self.format))
                .show_ui(ui, |ui| {
                    for &format in &formats {
                        ui.selectable_value(
                            &mut self.format,
                            format.to_owned(),
                            format!(".{format}"),
                        );
                    }
                });
            let capability = machine
                .exports
                .iter()
                .find(|c| c.mc_version == self.version && c.format == self.format);
            if ui
                .add_enabled(
                    capability.is_some(),
                    egui::Button::new(RichText::new("Download").color(ACCENT)),
                )
                .clicked()
            {
                let c = capability.unwrap();
                download(
                    &c.url,
                    &format!("{}-{}.{}", machine.name, c.mc_version, c.format),
                );
            }
        });
        if versions.is_empty() {
            ui.label("No lossless exports are available for this record.");
        }
        ui.label(RichText::new("Export targets describe file conversion. Movement is verified only in Java 1.12.2.").color(MUTED));
        ui.add_space(8.0);
        if ui.button("Download original file").clicked() {
            download(&machine.original_url, &machine.original_filename);
        }
    }
    fn detail(&mut self, ui: &mut egui::Ui, machine: Machine) {
        if ui.button("All machines").clicked() {
            navigate("");
            hide_viewer();
            return;
        }
        ui.heading(&machine.name);
        ui.add_space(12.0);
        if ui.available_width() > 850.0 {
            let total = ui.available_width();
            let left = (total * 0.36).clamp(310.0, 430.0);
            ui.horizontal_top(|ui| {
                ui.allocate_ui_with_layout(
                    Vec2::new(left, 0.0),
                    egui::Layout::top_down(egui::Align::Min),
                    |ui| {
                        ui.set_min_width(left);
                        ui.set_max_width(left);
                        Self::statistics(ui, &machine)
                    },
                );
                ui.add_space(12.0);
                ui.allocate_ui_with_layout(
                    Vec2::new((total - left - 24.0).max(1.0), 0.0),
                    egui::Layout::top_down(egui::Align::Min),
                    |ui| {
                        let width = (total - left - 24.0).max(1.0);
                        ui.set_min_width(width);
                        ui.set_max_width(width);
                        self.viewer(ui, &machine)
                    },
                );
            });
        } else {
            self.viewer(ui, &machine);
            ui.add_space(20.0);
            Self::statistics(ui, &machine);
        }
    }
}

impl eframe::App for App {
    fn update(&mut self, ctx: &egui::Context, _frame: &mut eframe::Frame) {
        ctx.request_repaint_after(Duration::from_millis(150));
        self.header(ctx);
        let route = get_route();
        egui::CentralPanel::default().frame(egui::Frame::new().fill(BG).inner_margin(24)).show(ctx,|ui|{
            egui::ScrollArea::vertical().auto_shrink([false,false]).id_salt(format!("page-{route}")).show(ui,|ui|{
                let content_width=ui.available_width().min(1320.0);
                let margin=((ui.available_width()-content_width)/2.0).max(0.0);
                ui.horizontal_top(|ui|{
                    ui.add_space(margin);
                    ui.allocate_ui_with_layout(Vec2::new(content_width,0.0),egui::Layout::top_down(egui::Align::Min),|ui|{
                        ui.set_min_width(content_width);ui.set_max_width(content_width);
                        if route.is_empty(){self.home(ui);}
                        else if let Some(machine)=route.parse::<i64>().ok().and_then(|id|self.catalog.machines.iter().find(|m|m.id==id)).cloned(){self.detail(ui,machine);}
                        else{hide_viewer();ui.heading("Machine not found");ui.label("This archive ID is unavailable.");if ui.button("All machines").clicked(){navigate("");}}
                        ui.add_space(32.0);ui.separator();
                        ui.label(RichText::new("Community schematics. Reproducible imports. Every archive change reviewed through a pull request.").size(14.0).color(MUTED));
                        ui.label(RichText::new("fmdb code: AGPL-3.0-only · Schematic attribution remains with its authors · Minecraft assets © Mojang").size(12.0).color(MUTED));
                        ui.hyperlink_to("Download corresponding source code","/source.zip");
                    });
                });
            });
        });
        let ids = self
            .visible
            .iter()
            .map(|&i| self.catalog.machines[i].id)
            .collect::<Vec<_>>();
        publish_state(
            &serde_json::to_string(&ids).unwrap_or_default(),
            &self.filter_error,
            &route,
        );
    }
    fn clear_color(&self, _: &egui::Visuals) -> [f32; 4] {
        [11.0 / 255.0, 17.0 / 255.0, 24.0 / 255.0, 1.0]
    }
}

fn image_url(path: &str) -> String {
    if path.starts_with('/') {
        let origin = web_sys::window()
            .and_then(|window| window.location().origin().ok())
            .unwrap_or_default();
        format!("{origin}{path}")
    } else {
        path.to_owned()
    }
}
