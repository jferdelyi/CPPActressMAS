/**************************************************************************
 *                                                                        *
 *  Description: CPPActressMas multi-agent framework                      *
 *  Website:     https://github.com/jferdelyi/CPPActressMAS               *
 *  Copyright:   (c) 2023-Today, Jean-François Erdelyi                    *
 *                                                                        *
 *  CPP version of ActressMAS by Florin Leon                              *
 *  https://github.com/florinleon/ActressMas                              *
 *                                                                        *
 *  This program and the accompanying materials are made available under  *
 *  the terms of the Eclipse Public License 2.0, which is available at    *
 *  https://www.eclipse.org/legal/epl-2.0/ and in the LICENSE file.       *
 *                                                                        *
 *  SPDX-License-Identifier: EPL-2.0                                      *
 *                                                                        *
 **************************************************************************/

//! The window: the dashboard of the art direction (P1). A header (the namespace read, the theme, the language), the
//! sections on the left, the page in the middle, the agent chosen on the right; below a width, the agent goes under the
//! page. The bar of the environment chosen and the actions on the agent drive the system; removing asks first, adding
//! reads its fields first, and the outcome of each action is said at the top of the page. Every control has a name in
//! the accessibility tree; the colours are the tokens of `tools/theme`.

use crate::icons;
use crate::model::{AddErrors, AgentPanel, AgentRow, AgentState, Controls, Dashboard, EnvironmentCard, Lang, Reading, Role, check_add, check_message, counted, number, said};
use crate::reader::{Act, Action, Command, Names, Outcome, Reader, ReaderConfig};
use crate::style::{self, Colors, measures};
use cam_protocol::doctor::{self, Findings, Status, examine};
use cam_protocol::network::Network;
use eframe::egui::accesskit::Live;
use eframe::egui::text::{LayoutJob, TextFormat};
use eframe::egui::{self, Align, Color32, CornerRadius, FontId, Frame, Layout, Margin, RichText, Sense, Stroke, StrokeKind, ThemePreference, Ui, WidgetInfo, WidgetType};
use std::thread::JoinHandle;
use std::time::{Duration, Instant};

/// The theme asked.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum ThemeChoice {
    /// The system's, followed when it changes.
    #[default]
    System,
    /// Light.
    Light,
    /// Dark.
    Dark,
}

impl ThemeChoice {
    /// The preference of egui for this theme.
    pub fn preference(self) -> ThemePreference {
        match self {
            Self::System => ThemePreference::System,
            Self::Light => ThemePreference::Light,
            Self::Dark => ThemePreference::Dark,
        }
    }

    fn word(self, lang: Lang) -> &'static str {
        match self {
            Self::System => lang.pick("Système", "System"),
            Self::Light => lang.pick("Clair", "Light"),
            Self::Dark => lang.pick("Sombre", "Dark"),
        }
    }

    fn key(self) -> &'static str {
        match self {
            Self::System => "system",
            Self::Light => "light",
            Self::Dark => "dark",
        }
    }
}

/// What the window keeps from one launch to the next.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Settings {
    /// The language.
    pub lang: Lang,
    /// The theme.
    pub theme: ThemeChoice,
    /// The namespace read.
    pub namespace: String,
}

impl Default for Settings {
    fn default() -> Self {
        Self { lang: Lang::default(), theme: ThemeChoice::System, namespace: "default".into() }
    }
}

const LANG_KEY: &str = "cam-console.lang";
const THEME_KEY: &str = "cam-console.theme";
const NAMESPACE_KEY: &str = "cam-console.namespace";

impl Settings {
    /// The settings kept, or the defaults.
    pub fn load(storage: Option<&dyn eframe::Storage>) -> Self {
        let mut settings = Self::default();
        if let Some(storage) = storage {
            settings.lang = match storage.get_string(LANG_KEY).as_deref() {
                Some("fr") => Lang::Fr,
                Some("en") => Lang::En,
                _ => settings.lang,
            };
            settings.theme = match storage.get_string(THEME_KEY).as_deref() {
                Some("light") => ThemeChoice::Light,
                Some("dark") => ThemeChoice::Dark,
                _ => ThemeChoice::System,
            };
            if let Some(namespace) = storage.get_string(NAMESPACE_KEY).filter(|namespace| !namespace.is_empty()) {
                settings.namespace = namespace;
            }
        }
        settings
    }

    fn save(&self, storage: &mut dyn eframe::Storage) {
        storage.set_string(LANG_KEY, if self.lang == Lang::En { "en".into() } else { "fr".into() });
        storage.set_string(THEME_KEY, self.theme.key().into());
        storage.set_string(NAMESPACE_KEY, self.namespace.clone());
    }
}

/// Where the readings come from: the reader thread, or readings given by a test (the commands are then kept).
pub enum Source {
    /// The reader thread, on the machine bus.
    Reader(Reader),
    /// Readings given at once; the commands the window sends are recorded.
    Given(Vec<Command>),
}

/// The pages of the window.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Page {
    /// The dashboard.
    Overview,
    /// The environments and the counters of the one chosen.
    Environments,
    /// Every agent of the namespace.
    Agents,
    /// The checks of `cam doctor`.
    Diagnostic,
}

/// A dialog open over the window.
enum Dialog {
    /// Remove an agent, or stop an environment, once confirmed.
    Confirm {
        /// The action, ready to be sent.
        act: Act,
        /// The agents of the environment, said when it is stopped.
        agents: usize,
        /// The focus given to Cancel, at its first frame.
        focused: bool,
    },
    /// Add an environment, created by the program of the environment chosen: its name, and what is wrong in it.
    Create {
        /// The id of the environment asked.
        environment: String,
        /// Its name.
        environment_name: String,
        /// The name written.
        name: String,
        /// What is wrong in it, said under it.
        error: Option<String>,
        /// The focus given to the name, at its first frame.
        focused: bool,
    },
    /// Add an agent to an environment: its fields, and what is wrong in them.
    Add {
        /// The id of the environment.
        environment: String,
        /// Its name.
        environment_name: String,
        /// The agent types it accepts.
        types: Vec<String>,
        /// The type chosen.
        agent_type: String,
        /// The name written.
        name: String,
        /// The saved state written, JSON or nothing.
        saved_state: String,
        /// What is wrong in them, said under each.
        errors: AddErrors,
        /// The focus given to the name, at its first frame.
        focused: bool,
    },
}

/// Below this width of the page, the agent goes under it instead of on the right.
const WIDE: f32 = 1100.0;

/// The width of the agent, on the right of the page.
const AGENT_WIDTH: f32 = 340.0;

/// Below this width of the window, the header takes two rows.
const NARROW: f32 = 1300.0;

/// The console.
pub struct ConsoleApp {
    settings: Settings,
    source: Source,
    dashboard: Dashboard,
    read_at: Option<Instant>,
    page: Page,
    environment: Option<String>,
    agent: Option<String>,
    search: String,
    namespace_field: String,
    doctor: Option<JoinHandle<cam_protocol::Result<Findings>>>,
    /// The last findings of the diagnostic, or why it failed (no error: its thread stopped).
    findings: Option<Result<Findings, Option<cam_protocol::error::Error>>>,
    /// The environment of the action asked whose outcome has not come yet.
    pending: Option<String>,
    /// The outcome of the last action, said at the top of the page.
    banner: Option<Outcome>,
    /// The dialog open.
    dialog: Option<Dialog>,
    /// The destination chosen for the agent shown.
    destination: Option<String>,
    /// The message written to the agent shown, read as JSON when asked, and what is wrong in it.
    message: String,
    message_json: bool,
    message_error: Option<String>,
}

impl ConsoleApp {
    /// The console with its settings and its source of readings; the readings given are taken at once.
    pub fn new(cc: &eframe::CreationContext<'_>, settings: Settings, source: Source, readings: Vec<Reading>) -> Self {
        style::install(&cc.egui_ctx);
        cc.egui_ctx.set_theme(settings.theme.preference());
        let mut dashboard = Dashboard::default();
        let read_at = (!readings.is_empty()).then(Instant::now);
        for reading in readings {
            dashboard.update(reading);
        }
        let namespace_field = settings.namespace.clone();
        let mut app = Self {
            settings,
            source,
            dashboard,
            read_at,
            page: Page::Overview,
            environment: None,
            agent: None,
            search: String::new(),
            namespace_field,
            doctor: None,
            findings: None,
            pending: None,
            banner: None,
            dialog: None,
            destination: None,
            message: String::new(),
            message_json: false,
            message_error: None,
        };
        app.keep_selection();
        app
    }

    /// The console reading what its settings name: a namespace of the machine, or a URL (Zenoh, MQTT).
    pub fn from_settings(cc: &eframe::CreationContext<'_>, settings: Settings) -> Self {
        let config = ReaderConfig::of_text(&settings.namespace);
        Self::with_reader(cc, settings, config)
    }

    /// The console with a reader of its own (a rendezvous folder of a test, another period).
    pub fn with_reader(cc: &eframe::CreationContext<'_>, settings: Settings, config: ReaderConfig) -> Self {
        Self::new(cc, settings, Source::Reader(Reader::spawn(config)), Vec::new())
    }

    /// The commands sent, when the readings were given (the tests).
    pub fn commands(&self) -> &[Command] {
        match &self.source {
            Source::Given(commands) => commands,
            Source::Reader(_) => &[],
        }
    }

    /// The page shown.
    pub fn page(&self) -> Page {
        self.page
    }

    /// Take the outcome of an action (the reader gives it, or a test): the window says it at the top of the page, the
    /// actions of its environment can be made again; an agent moved stays chosen in its destination (it keeps its id),
    /// an agent removed, or an environment stopped, is chosen no more.
    pub fn take_outcome(&mut self, outcome: Outcome) {
        if self.pending.as_deref() == Some(outcome.act.environment.as_str()) {
            self.pending = None;
        }
        if outcome.succeeded() {
            match &outcome.act.action {
                Action::Move { agent, to } => self.select(Some(to.clone()), Some(agent.clone())),
                Action::Remove { agent } if self.agent.as_deref() == Some(agent.as_str()) => self.select(Some(outcome.act.environment.clone()), None),
                Action::Stop if self.environment.as_deref() == Some(outcome.act.environment.as_str()) => self.select(None, None),
                _ => {}
            }
        }
        self.banner = Some(outcome);
    }

    /// Ask an action of an environment; its other actions wait for its outcome.
    fn act(&mut self, environment: String, action: Action, names: Names) {
        self.pending = Some(environment.clone());
        self.send(Command::Act(Act { environment, action, names }));
    }

    /// The card of the environment chosen.
    fn chosen_card(&self) -> Option<EnvironmentCard> {
        let id = self.environment.as_deref()?;
        self.dashboard.cards(self.lang()).into_iter().find(|card| card.id == id)
    }

    fn send(&mut self, command: Command) {
        match &mut self.source {
            Source::Reader(reader) => reader.send(command),
            Source::Given(commands) => commands.push(command),
        }
    }

    fn select(&mut self, environment: Option<String>, agent: Option<String>) {
        if self.environment != environment || self.agent != agent {
            self.environment = environment.clone();
            self.agent = agent.clone();
            self.send(Command::Select { environment, agent });
        }
    }

    /// The environment chosen stays one that exists; the first one is chosen when none is.
    fn keep_selection(&mut self) {
        let cards = self.dashboard.cards(self.settings.lang);
        let exists = |id: &Option<String>| id.as_ref().is_some_and(|id| cards.iter().any(|card| &card.id == id));
        if !exists(&self.environment) {
            let first = cards.first().map(|card| card.id.clone());
            self.select(first, None);
        }
    }

    fn lang(&self) -> Lang {
        self.settings.lang
    }

    /// The namespace read and its network in words, as the last reading says them (the field may hold a URL), or as
    /// the field names them before the first reading.
    fn place(&self) -> (String, Option<String>) {
        match self.dashboard.reading() {
            Some(reading) => (reading.namespace.clone(), reading.network.clone()),
            None => {
                let config = ReaderConfig::of_text(&self.settings.namespace);
                (config.namespace, config.network.describe())
            }
        }
    }

    fn header(&mut self, ui: &mut Ui, colors: &Colors, narrow: bool) {
        if narrow {
            // Too narrow for one row: the settings go up to a second row, on the right
            ui.add_space(6.0);
            ui.horizontal(|ui| self.reading_state(ui, colors));
            ui.horizontal(|ui| self.header_settings(ui));
        } else {
            ui.horizontal_centered(|ui| {
                self.reading_state(ui, colors);
                self.header_settings(ui);
            });
        }
    }

    /// The name of the tool and the state of the reading.
    fn reading_state(&mut self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        ui.label(RichText::new("CAM").font(FontId::new(15.0, egui::FontFamily::Name(icons::TITLES.into()))));
        ui.label(RichText::new("Console").color(colors.text_muted));
        ui.add_space(16.0);
        // The state of the reading, said in words with its dot
        let reading = self.dashboard.reading();
        let (dot, said) = match reading {
            None => (colors.text_muted, lang.pick("Lecture en cours…", "Reading…").to_string()),
            // The state only: why, in words that wrap, is in the card of the environments
            Some(reading) if reading.error.is_some() => (colors.critical, lang.pick("Espace inaccessible", "Namespace not reachable").to_string()),
            Some(reading) => (colors.good, format!("{} · {} · {}", reading.network.as_deref().unwrap_or(lang.pick("Boucle de la machine", "Loopback of the machine")), reading.namespace, processes(reading.processes, lang))),
        };
        Frame::new().fill(colors.surface_2).stroke(Stroke::new(1.0, colors.border)).corner_radius(CornerRadius::same(14)).inner_margin(Margin::symmetric(12, 4)).show(ui, |ui| {
            ui.horizontal(|ui| {
                dot_shape(ui, dot);
                ui.label(said);
            });
        });
        // What may be done depends on the environment: its bar says it
        let ago = self.read_at.map_or(0, |at| at.elapsed().as_secs());
        icon(ui, icons::EYE, 15.0, colors.text_muted);
        ui.label(RichText::new(lang.pick(&format!("Lu il y a {ago} s"), &format!("Read {ago} s ago"))).color(colors.text_muted));
    }

    /// The namespace, the theme and the language at the right end of the header, laid out from left to right: Tab reaches
    /// them in the order they are read. Their width is the one drawn at the frame before.
    fn header_settings(&mut self, ui: &mut Ui) {
        let lang = self.lang();
        let width_id = ui.id().with("settings-width");
        let width: f32 = ui.data(|data| data.get_temp(width_id)).unwrap_or(0.0);
        ui.add_space((ui.available_width() - width).max(0.0));
        let label = ui.label(lang.pick("Espace", "Namespace"));
        let left = label.rect.left();
        let field = ui
            .add(text_field(ui, &mut self.namespace_field, 240.0).font(egui::TextStyle::Monospace))
            .labelled_by(label.id)
            .on_hover_text(lang.pick("Un espace de la machine (site), ou une URL : zenoh://hôte:7447/site, mqtt://hôte/site", "A namespace of the machine (site), or a URL: zenoh://host:7447/site, mqtt://host/site"));
        if field.lost_focus() && self.namespace_field.trim() != self.settings.namespace {
            self.settings.namespace = self.namespace_field.trim().to_string();
            self.environment = None;
            self.agent = None;
            self.findings = None;
            // The outcomes and the fields of another namespace are not said in this one
            self.pending = None;
            self.banner = None;
            self.dialog = None;
            self.destination = None;
            self.message.clear();
            self.message_error = None;
            self.send(Command::Namespace(self.settings.namespace.clone()));
        }
        let mut theme = self.settings.theme;
        let label = ui.label(lang.pick("Thème", "Theme"));
        egui::ComboBox::from_id_salt("theme")
            .selected_text(theme.word(lang))
            .show_ui(ui, |ui| {
                for choice in [ThemeChoice::System, ThemeChoice::Light, ThemeChoice::Dark] {
                    ui.selectable_value(&mut theme, choice, choice.word(lang));
                }
            })
            .response
            .labelled_by(label.id);
        if theme != self.settings.theme {
            self.settings.theme = theme;
            ui.ctx().set_theme(theme.preference());
        }
        let mut lang_choice = self.settings.lang;
        let label = ui.label(lang.pick("Langue", "Language"));
        let last = egui::ComboBox::from_id_salt("language")
            .selected_text(if lang_choice == Lang::Fr { "Français" } else { "English" })
            .show_ui(ui, |ui| {
                ui.selectable_value(&mut lang_choice, Lang::Fr, "Français");
                ui.selectable_value(&mut lang_choice, Lang::En, "English");
            })
            .response
            .labelled_by(label.id);
        self.settings.lang = lang_choice;
        // Wider or narrower than the frame before (a language changed): laid out again at the next frame
        let drawn = last.rect.right() - left;
        if (drawn - width).abs() > 0.5 {
            ui.data_mut(|data| data.insert_temp(width_id, drawn));
            ui.ctx().request_repaint();
        }
    }

    fn nav(&mut self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        let tiles = self.dashboard.tiles();
        let items = [
            (Page::Overview, icons::OVERVIEW, lang.pick("Vue d'ensemble", "Overview"), None),
            (Page::Environments, icons::ENVIRONMENT, lang.pick("Environnements", "Environments"), tiles.as_ref().map(|tiles| tiles.environments)),
            (Page::Agents, icons::AGENT, "Agents", tiles.as_ref().map(|tiles| tiles.agents)),
            (Page::Diagnostic, icons::DIAGNOSTIC, lang.pick("Diagnostic", "Diagnostic"), None),
        ];
        ui.add_space(8.0);
        for (page, icon, label, count) in items {
            let selected = self.page == page;
            let (rect, response) = ui.allocate_exact_size(egui::vec2(ui.available_width(), measures().row), Sense::click());
            let fill = if selected {
                colors.nav_selected_bg
            } else if response.hovered() {
                colors.nav_hover
            } else {
                Color32::TRANSPARENT
            };
            let painter = ui.painter();
            painter.rect_filled(rect, CornerRadius::same(10), fill);
            if selected {
                painter.rect_filled(egui::Rect::from_min_size(rect.min, egui::vec2(3.0, rect.height())), CornerRadius::same(2), colors.nav_marker);
            }
            let text = if selected { colors.nav_selected_text } else { colors.nav_text };
            painter.text(rect.left_center() + egui::vec2(14.0, 0.0), egui::Align2::LEFT_CENTER, icon.glyph, FontId::new(16.0, egui::FontFamily::Name(icons::ICONS.into())), if selected { colors.nav_selected_icon } else { text });
            painter.text(rect.left_center() + egui::vec2(40.0, 0.0), egui::Align2::LEFT_CENTER, label, FontId::proportional(14.0), text);
            if let Some(count) = count {
                painter.text(rect.right_center() - egui::vec2(12.0, 0.0), egui::Align2::RIGHT_CENTER, number(count as f64, 0, lang), FontId::proportional(12.0), colors.nav_muted);
            }
            response.widget_info(|| WidgetInfo::selected(WidgetType::SelectableLabel, true, selected, label));
            if response.clicked() {
                self.page = page;
            }
        }
    }

    fn overview(&mut self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        if self.dashboard.reading().is_none() {
            return;
        }
        ui.heading(lang.pick("Vue d'ensemble", "Overview"));
        let cards = self.dashboard.cards(lang);
        // No figure for a namespace that could not be read: the card of the environments says why
        if let Some(tiles) = self.dashboard.tiles() {
            ui.label(
                RichText::new(format!(
                    "{} {} · {} · {} · {}",
                    lang.pick("Espace", "Namespace"),
                    self.place().0,
                    counted(tiles.environments, lang, ("environnement", "environnements"), ("environment", "environments")),
                    agents(tiles.agents, lang),
                    processes(tiles.processes, lang)
                ))
                .color(colors.text_muted),
            );
            ui.add_space(12.0);
            let alive: usize = cards.iter().filter_map(|card| card.states).map(|(alive, _, _)| alive).sum();
            let rate = tiles.messages_per_second.map_or_else(|| "·".to_string(), |rate| number(rate, 0, lang));
            let lost_where = if tiles.lost_in.is_empty() {
                lang.pick("aucun depuis l'ouverture", "none since the start").to_string()
            } else {
                format!("{} {}", lang.pick("dans", "in"), tiles.lost_in.iter().map(|name| quoted(name, lang)).collect::<Vec<_>>().join(", "))
            };
            let tile_list: Vec<(String, String, String, Option<Vec<f64>>)> = vec![
                (lang.pick("Environnements en ligne", "Environments online").into(), tiles.environments.to_string(), format!("{} {}", lang.pick("sur", "on"), processes(tiles.processes, lang)), None),
                (
                    "Agents".into(),
                    number(tiles.agents as f64, 0, lang),
                    format!("{}, {}", counted(alive, lang, ("vivant", "vivants"), ("alive", "alive")), counted(tiles.in_transit, lang, ("en transit", "en transit"), ("in transit", "in transit"))),
                    None,
                ),
                (lang.pick("Messages reçus par seconde", "Messages received per second").into(), rate, String::new(), Some(tiles.messages_history.clone())),
                (lang.pick("Messages perdus (comptés)", "Messages lost (counted)").into(), number(tiles.lost as f64, 0, lang), lost_where, None),
            ];
            let titles: Vec<String> = tile_list.iter().map(|(label, ..)| label.clone()).collect();
            grid(ui, "tiles", &tile_list, 170.0, |ui, (label, value, below, history)| {
                card_frame(ui, colors, false, "", |ui| {
                    // Each title takes the height of the tallest one: a title on two lines does not push its figure down
                    let tallest = tallest_text(ui, &titles);
                    let title = ui.label(RichText::new(label).color(colors.text_muted));
                    ui.add_space((tallest - title.rect.height()).max(0.0));
                    ui.label(RichText::new(value).font(FontId::new(measures().font_size_figure, egui::FontFamily::Name(icons::TITLES.into()))));
                    if let Some(history) = history {
                        sparkline(ui, colors, history, label, lang);
                    } else if !below.is_empty() {
                        ui.label(RichText::new(below).color(colors.text_muted));
                    }
                });
                None::<()>
            });
            ui.add_space(20.0);
        }
        self.environment_cards(ui, colors, &cards, true);
        self.environment_bar(ui, colors);
        ui.add_space(20.0);
        self.agents_of_environment(ui, colors);
    }

    /// The bar of the environment chosen: its state in words, Pause or Resume, One turn, Add an agent, Add an
    /// environment (created by its program), Stop it once confirmed; grey, and why, when they cannot be made.
    fn environment_bar(&mut self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        let Some(card) = self.chosen_card() else {
            return;
        };
        let controls = card.controls(self.pending.as_deref() == Some(card.id.as_str()), lang);
        let enabled = controls.act.is_ok();
        let mut asked = None;
        let (mut add, mut create, mut stop) = (false, false, false);
        card_frame(ui, colors, false, "", |ui| {
            ui.horizontal_wrapped(|ui| {
                // Its state in words beside its icon, never the colour alone (WCAG 1.4.1); none when it is not known
                if !card.silent && !card.admin_off && card.role != Role::None {
                    let (glyph, color, word) = if controls.paused { (icons::PAUSE, colors.st_suspended, lang.pick("En pause", "Paused")) } else { (icons::PLAY, colors.good, lang.pick("En marche", "Running")) };
                    icon(ui, glyph, 16.0, color);
                    ui.label(RichText::new(word).strong());
                    ui.add_space(12.0);
                }
                let (glyph, words, action) = if controls.paused { (icons::PLAY, lang.pick("Reprendre", "Resume"), Action::Resume) } else { (icons::PAUSE, "Pause", Action::Pause) };
                // Icons only, so that the bar holds on one line; their words in their tooltip and for a screen reader
                if icon_button(ui, glyph, words, words, enabled).clicked() {
                    asked = Some(action);
                }
                let tip = lang.pick("Un tour : joue un tour, puis met en pause", "One turn: plays one turn, then pauses");
                if icon_button(ui, icons::STEP, lang.pick("Un tour", "One turn"), tip, enabled).clicked() {
                    asked = Some(Action::Step);
                }
                let words = lang.pick("Ajouter un agent…", "Add an agent…");
                add = icon_button(ui, icons::USER_PLUS, words, words, enabled).clicked();
                let words = lang.pick("Ajouter un environnement…", "Add an environment…");
                create = icon_button(ui, icons::SQUARE_PLUS, words, words, enabled).clicked();
                let words = lang.pick("Arrêter l'environnement…", "Stop the environment…");
                stop = icon_button(ui, icons::TRASH, words, words, enabled).clicked();
            });
            if let Err(why) = &controls.act {
                ui.label(RichText::new(why).color(colors.text_muted));
            }
        });
        if let Some(action) = asked {
            self.act(card.id.clone(), action, Names { environment: card.name.clone(), ..Names::default() });
        }
        if create {
            self.dialog = Some(Dialog::Create { environment: card.id.clone(), environment_name: card.name.clone(), name: String::new(), error: None, focused: false });
        }
        if stop {
            let act = Act { environment: card.id.clone(), action: Action::Stop, names: Names { environment: card.name.clone(), ..Names::default() } };
            self.dialog = Some(Dialog::Confirm { act, agents: card.agents, focused: false });
        }
        if add {
            let types = card.types.clone().unwrap_or_default();
            let agent_type = types.first().cloned().unwrap_or_default();
            self.dialog = Some(Dialog::Add { environment: card.id, environment_name: card.name, types, agent_type, name: String::new(), saved_state: String::new(), errors: AddErrors::default(), focused: false });
        }
    }

    /// The cards of the environments, under their section title when the page has another title.
    fn environment_cards(&mut self, ui: &mut Ui, colors: &Colors, cards: &[EnvironmentCard], titled: bool) {
        let lang = self.lang();
        ui.horizontal(|ui| {
            if titled {
                ui.label(RichText::new(lang.pick("Environnements", "Environments")).font(FontId::new(15.0, egui::FontFamily::Name(icons::TITLES.into()))));
            }
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                for (color, word) in [(colors.st_dead, lang.pick("Morts", "Dead")), (colors.st_transit, lang.pick("En transit", "In transit")), (colors.st_active, lang.pick("Vivants", "Alive"))] {
                    ui.label(RichText::new(word).color(colors.text_muted).size(12.0));
                    key(ui, color);
                }
            });
        });
        if cards.is_empty() {
            self.empty_namespace(ui, colors);
            return;
        }
        let selected = self.environment.clone();
        let clicked = grid(ui, "environments", cards, 260.0, |ui, card| {
            let is_selected = selected.as_deref() == Some(card.id.as_str());
            card_frame(ui, colors, is_selected, &card.name, |ui| {
                ui.horizontal(|ui| {
                    icon(ui, icons::ENVIRONMENT, 16.0, colors.text);
                    ui.label(RichText::new(&card.name).font(FontId::new(14.0, egui::FontFamily::Name(icons::TITLES.into()))));
                });
                if let Some(states) = card.states {
                    state_bar(ui, colors, states, lang);
                }
                // The facts of the environment
                let mut facts: Vec<(String, Color32)> = vec![(agents(card.agents, lang), colors.text_muted)];
                if card.silent {
                    facts.push((lang.pick("sans réponse", "no answer").into(), colors.critical));
                } else if card.admin_off {
                    facts.push((lang.pick("administration coupée", "administration off").into(), colors.warning));
                } else {
                    facts.push((card.mode.clone(), colors.text_muted));
                    if card.paused {
                        facts.push((lang.pick("en pause", "paused").into(), colors.text_muted));
                    } else {
                        facts.push((
                            card.turns_per_second.map_or_else(|| lang.pick("tours/s à la prochaine lecture", "turns/s at the next reading").to_string(), |rate| format!("{} {}", number(rate, 0, lang), lang.pick("tours/s", "turns/s"))),
                            colors.text_muted,
                        ));
                    }
                    facts.push((counted(usize::try_from(card.lost).unwrap_or(usize::MAX), lang, ("perdu", "perdus"), ("lost", "lost")), if card.lost > 0 { colors.warning } else { colors.text_muted }));
                }
                facts.push((format!("{} {}", lang.pick("processus", "process"), card.node), colors.text_muted));
                fact_lines(ui, colors, &facts);
            })
            .then(|| card.id.clone())
        });
        if let Some(id) = clicked {
            self.select(Some(id), None);
        }
    }

    fn empty_namespace(&self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        let error = self.dashboard.reading().and_then(|reading| reading.error.as_ref().map(|error| said(error, &reading.namespace, lang)));
        card_frame(ui, colors, false, "", |ui| match error {
            Some(error) => {
                ui.label(RichText::new(lang.pick("Espace inaccessible", "Namespace not reachable")).color(colors.critical).strong());
                ui.label(RichText::new(error).color(colors.text_muted));
            }
            None => {
                let (namespace, network) = self.place();
                let place = network.map_or_else(|| lang.pick("sur cette machine.", "on this machine.").to_string(), |network| format!("{} {network}.", lang.pick("sur", "on")));
                ui.label(format!("{} {} {place}", lang.pick("Aucun environnement dans l'espace", "No environment in namespace"), quoted(&namespace, lang)));
                ui.label(RichText::new(lang.pick("Lancez un programme CAM dans cet espace, ou choisissez un autre espace en haut.", "Start a CAM program in this namespace, or choose another namespace at the top.")).color(colors.text_muted));
            }
        });
    }

    fn search_field(&mut self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
            let field = ui.add(text_field(ui, &mut self.search, 220.0).hint_text(lang.pick("nom de l'agent", "name of the agent")));
            let label = ui.label(lang.pick("Chercher", "Search"));
            icon(ui, icons::SEARCH, 14.0, colors.text_muted);
            let _ = field.labelled_by(label.id);
        });
    }

    fn agents_of_environment(&mut self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        let Some(environment) = self.environment.clone() else {
            return;
        };
        let name = self.dashboard.cards(lang).into_iter().find(|card| card.id == environment).map(|card| card.name).unwrap_or_default();
        ui.horizontal(|ui| {
            ui.label(RichText::new(format!("{} {}", lang.pick("Agents de", "Agents of"), quoted(&name, lang))).font(FontId::new(15.0, egui::FontFamily::Name(icons::TITLES.into()))));
            self.search_field(ui, colors);
        });
        let agents = self.dashboard.agents(&environment, &self.search);
        if agents.is_empty() {
            ui.label(
                RichText::new(if self.search.is_empty() { lang.pick("Aucun agent lu dans cet environnement.", "No agent read in this environment.") } else { lang.pick("Aucun agent de ce nom.", "No agent of that name.") }).color(colors.text_muted),
            );
            return;
        }
        let rows: Vec<(String, AgentRow)> = agents.into_iter().map(|agent| (environment.clone(), agent)).collect();
        self.agent_cards(ui, colors, &rows, false);
    }

    fn agent_cards(&mut self, ui: &mut Ui, colors: &Colors, rows: &[(String, AgentRow)], with_environment: bool) {
        let lang = self.lang();
        let selected = self.agent.clone();
        let names: Vec<(String, String)> = self.dashboard.cards(lang).into_iter().map(|card| (card.id, card.name)).collect();
        let clicked = grid(ui, "agents", rows, 180.0, |ui, (environment, agent)| {
            let is_selected = selected.as_deref() == Some(agent.id.as_str());
            card_frame(ui, colors, is_selected, &agent.name, |ui| {
                ui.label(RichText::new(&agent.name).font(FontId::new(14.0, egui::FontFamily::Name(icons::TITLES.into()))));
                ui.label(RichText::new(agent.type_name.clone().unwrap_or_else(|| "·".into())).color(colors.text_muted));
                if with_environment {
                    let name = names.iter().find(|(id, _)| id == environment).map(|(_, name)| name.clone()).unwrap_or_default();
                    ui.label(RichText::new(name).color(colors.text_muted));
                }
                state_word(ui, colors, &agent.state, lang);
            })
            .then(|| (environment.clone(), agent.id.clone()))
        });
        if let Some((environment, agent)) = clicked {
            self.select(Some(environment), Some(agent));
        }
    }

    fn environments_page(&mut self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        ui.heading(lang.pick("Environnements", "Environments"));
        ui.add_space(12.0);
        let cards = self.dashboard.cards(lang);
        self.environment_cards(ui, colors, &cards, false);
        self.environment_bar(ui, colors);
        let Some(environment) = self.environment.clone() else {
            return;
        };
        let Some(reading) = self.dashboard.reading() else {
            return;
        };
        let Some(answer) = reading.environments.iter().find(|candidate| candidate.info.id == environment).and_then(|candidate| candidate.environment.clone()) else {
            return;
        };
        ui.add_space(20.0);
        ui.label(RichText::new(lang.pick("Compteurs du transport", "Counters of the transport")).font(FontId::new(15.0, egui::FontFamily::Name(icons::TITLES.into()))));
        card_frame(ui, colors, false, "", |ui| {
            egui::Grid::new("counters").num_columns(2).spacing(egui::vec2(24.0, 6.0)).show(ui, |ui| {
                for (name, label) in counter_labels(lang) {
                    ui.label(RichText::new(label).color(colors.text_muted));
                    ui.label(answer["statistics"][name].as_u64().map_or_else(|| "·".to_string(), |count| number(count as f64, 0, lang)));
                    ui.end_row();
                }
                ui.label(RichText::new(lang.pick("Frontières de tour", "Turn boundaries")).color(colors.text_muted));
                ui.label(answer["boundaries"].as_u64().map_or_else(|| "·".to_string(), |count| number(count as f64, 0, lang)));
                ui.end_row();
            });
        });
    }

    fn agents_page(&mut self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        ui.horizontal(|ui| {
            ui.heading("Agents");
            self.search_field(ui, colors);
        });
        ui.add_space(12.0);
        let rows: Vec<(String, AgentRow)> = self.dashboard.cards(lang).into_iter().flat_map(|card| self.dashboard.agents(&card.id, &self.search).into_iter().map(move |agent| (card.id.clone(), agent))).collect();
        if rows.is_empty() {
            ui.label(RichText::new(lang.pick("Aucun agent lu dans l'espace.", "No agent read in the namespace.")).color(colors.text_muted));
            return;
        }
        self.agent_cards(ui, colors, &rows, true);
    }

    fn diagnostic(&mut self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        ui.heading(lang.pick("Diagnostic", "Diagnostic"));
        ui.label(RichText::new(lang.pick("Les vérifications de cam doctor, sur la machine ou sur le réseau de l'espace.", "The checks of cam doctor, on the machine or on the network of the namespace.")).color(colors.text_muted));
        ui.add_space(12.0);
        if let Some(handle) = self.doctor.take_if(|handle| handle.is_finished()) {
            self.findings = Some(match handle.join() {
                Ok(result) => result.map_err(Some),
                Err(_) => Err(None),
            });
        }
        let running = self.doctor.is_some();
        let button = egui::Button::new(RichText::new(if running { lang.pick("Vérification…", "Checking…") } else { lang.pick("Vérifier", "Check") }).color(colors.on_accent)).fill(colors.accent).min_size(egui::vec2(0.0, 32.0));
        if ui.add_enabled(!running, button).clicked() {
            let text = self.settings.namespace.clone();
            self.doctor = Some(std::thread::spawn(move || {
                let (network, namespace) = Network::of_text(&text, "default")?;
                examine(&network, &namespace, Duration::from_millis(150), Duration::from_secs(2))
            }));
        }
        ui.add_space(12.0);
        match &self.findings {
            None => {}
            Some(Err(error)) => {
                let error = error.as_ref().map_or_else(|| lang.pick("La vérification s'est arrêtée.", "The check stopped.").to_string(), |error| said(error, &ReaderConfig::of_text(&self.settings.namespace).namespace, lang));
                ui.label(RichText::new(error).color(colors.critical));
            }
            Some(Ok(findings)) => {
                let checks = doctor::checks(findings, lang, lang.pick("délai", "deadline"), &|error| said(error, &ReaderConfig::of_text(&self.settings.namespace).namespace, lang));
                card_frame(ui, colors, false, "", |ui| {
                    for check in &checks {
                        ui.horizontal_wrapped(|ui| {
                            let (glyph, color) = match check.status {
                                Status::Ok => (icons::OK, colors.good),
                                Status::Warning => (icons::WARNING, colors.warning),
                                Status::Error => (icons::ERROR, colors.critical),
                            };
                            self::icon(ui, glyph, 15.0, color);
                            ui.label(RichText::new(check.status.word(lang)).color(color).strong());
                            ui.label(RichText::new(format!("{} :", check.name.name(lang))).strong());
                            ui.label(&check.detail);
                        });
                    }
                });
                ui.add_space(8.0);
                ui.label(RichText::new(doctor::summary(&checks, lang)).strong());
            }
        }
        if running {
            ui.ctx().request_repaint_after(Duration::from_millis(100));
        }
    }

    fn inspector(&mut self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        let Some(panel) = self.dashboard.agent(lang) else {
            ui.label(RichText::new(lang.pick("Agent", "Agent")).color(colors.text_muted));
            ui.label(RichText::new(lang.pick("Choisissez un agent pour voir ses observables et son état sauvegardé.", "Choose an agent to see its observables and its saved state.")).color(colors.text_muted));
            return;
        };
        ui.label(RichText::new("Agent").color(colors.text_muted));
        ui.heading(&panel.name);
        state_word(ui, colors, &panel.state, lang);
        ui.add_space(8.0);
        egui::Grid::new("agent").num_columns(2).spacing(egui::vec2(16.0, 6.0)).show(ui, |ui| {
            ui.label(RichText::new("Type").color(colors.text_muted));
            ui.label(&panel.type_name);
            ui.end_row();
            ui.label(RichText::new("Id").color(colors.text_muted));
            ui.horizontal(|ui| {
                ui.label(RichText::new(&panel.id).monospace());
                let copy = ui.add(egui::Button::new(icons::COPY.text(14.0))).on_hover_text(lang.pick("Copier l'id", "Copy the id"));
                copy.widget_info(|| WidgetInfo::labeled(WidgetType::Button, true, lang.pick("Copier l'id", "Copy the id")));
                if copy.clicked() {
                    ui.ctx().copy_text(panel.id.clone());
                }
            });
            ui.end_row();
            ui.label(RichText::new(lang.pick("Environnement", "Environment")).color(colors.text_muted));
            ui.label(&panel.environment);
            ui.end_row();
            ui.label(RichText::new(lang.pick("Processus", "Process")).color(colors.text_muted));
            ui.label(RichText::new(&panel.node).monospace());
            ui.end_row();
        });
        ui.add_space(16.0);
        ui.label(RichText::new("Observables").font(FontId::new(14.0, egui::FontFamily::Name(icons::TITLES.into()))));
        if panel.observables.is_empty() {
            ui.label(RichText::new(lang.pick("Aucune observable publiée.", "No observable published.")).color(colors.text_muted));
        } else {
            egui::Grid::new("observables").num_columns(2).spacing(egui::vec2(16.0, 6.0)).show(ui, |ui| {
                for (name, value) in &panel.observables {
                    ui.label(RichText::new(name).monospace().color(colors.text_muted));
                    ui.label(value);
                    ui.end_row();
                }
            });
        }
        ui.add_space(16.0);
        ui.label(RichText::new(lang.pick("État sauvegardé", "Saved state")).font(FontId::new(14.0, egui::FontFamily::Name(icons::TITLES.into()))));
        match &panel.saved_state {
            Some(state) => {
                Frame::new().fill(colors.surface_2).corner_radius(CornerRadius::same(10)).inner_margin(Margin::same(12)).show(ui, |ui| {
                    ui.set_min_width(ui.available_width());
                    ui.label(RichText::new(state).monospace());
                });
            }
            None => {
                ui.label(RichText::new(lang.pick("Aucun état sauvegardé.", "No saved state.")).color(colors.text_muted));
            }
        }
        ui.add_space(8.0);
        ui.label(RichText::new(lang.pick("Ce que l'agent publie et sauvegarde, tel qu'il l'écrit.", "What the agent publishes and saves, as it writes it.")).size(12.0).color(colors.text_muted));
        ui.add_space(16.0);
        self.agent_actions(ui, colors, &panel);
    }

    /// The actions on the agent shown: move it where its type is accepted, remove it once confirmed, send it a message;
    /// grey, and why, when they cannot be made.
    fn agent_actions(&mut self, ui: &mut Ui, colors: &Colors, panel: &AgentPanel) {
        let lang = self.lang();
        let Some(card) = self.dashboard.cards(lang).into_iter().find(|card| card.id == panel.environment_id) else {
            return;
        };
        let controls = card.controls(self.pending.as_deref() == Some(card.id.as_str()), lang);
        ui.label(RichText::new("Actions").font(FontId::new(14.0, egui::FontFamily::Name(icons::TITLES.into()))));
        if let Err(why) = &controls.act {
            ui.label(RichText::new(why).color(colors.text_muted));
        }
        // The ids of the controls do not depend on the reason above them: a control keeps its focus when it comes or goes
        ui.scope_builder(egui::UiBuilder::new().id(egui::Id::new("cam-console.agent-actions")), |ui| self.agent_controls(ui, colors, panel, &card, &controls));
    }

    /// The controls of the actions on the agent shown.
    fn agent_controls(&mut self, ui: &mut Ui, colors: &Colors, panel: &AgentPanel, card: &EnvironmentCard, controls: &Controls) {
        let lang = self.lang();
        let enabled = controls.act.is_ok();
        let names = Names { environment: card.name.clone(), agent: panel.name.clone(), ..Names::default() };
        let agent_type = (panel.type_name != "·").then_some(panel.type_name.as_str());
        match self.dashboard.destinations(&card.id, agent_type, lang) {
            Ok(destinations) => {
                if !destinations.iter().any(|(id, _)| Some(id) == self.destination.as_ref()) {
                    self.destination = destinations.first().map(|(id, _)| id.clone());
                }
                let mut chosen = self.destination.clone();
                let mut moved = false;
                ui.horizontal_wrapped(|ui| {
                    let label = ui.label(lang.pick("Déplacer vers", "Move to"));
                    let shown = destinations.iter().find(|(id, _)| Some(id) == chosen.as_ref()).map(|(_, name)| name.clone()).unwrap_or_default();
                    ui.add_enabled_ui(enabled, |ui| {
                        egui::ComboBox::from_id_salt("destination")
                            .selected_text(shown)
                            .show_ui(ui, |ui| {
                                for (id, name) in &destinations {
                                    ui.selectable_value(&mut chosen, Some(id.clone()), name);
                                }
                            })
                            .response
                            .labelled_by(label.id);
                    });
                    moved = action_button(ui, icons::MOVE, lang.pick("Déplacer", "Move"), enabled).clicked();
                });
                self.destination = chosen;
                if moved && let Some((to, name)) = destinations.iter().find(|(id, _)| Some(id) == self.destination.as_ref()).cloned() {
                    self.act(card.id.clone(), Action::Move { agent: panel.id.clone(), to }, Names { destination: name, ..names.clone() });
                }
            }
            Err(why) => {
                ui.label(RichText::new(why).color(colors.text_muted));
            }
        }
        if action_button(ui, icons::TRASH, lang.pick("Retirer…", "Remove…"), enabled).clicked() {
            self.dialog = Some(Dialog::Confirm { act: Act { environment: card.id.clone(), action: Action::Remove { agent: panel.id.clone() }, names: names.clone() }, agents: 0, focused: false });
        }
        ui.add_space(12.0);
        let label = ui.label("Message");
        let field = text_field(ui, &mut self.message, ui.available_width()).id_salt("message");
        ui.add_enabled(enabled, field).labelled_by(label.id);
        let mut sent = false;
        ui.horizontal(|ui| {
            check_box(ui, egui::Checkbox::new(&mut self.message_json, "JSON"), enabled).on_hover_text(lang.pick("Le message est du JSON, lu avant l'envoi", "The message is JSON, read before it is sent"));
            sent = action_button(ui, icons::SEND, lang.pick("Envoyer", "Send"), enabled).clicked();
        });
        // Under the controls: the error does not move them
        field_error(ui, colors, self.message_error.as_deref());
        if sent {
            match check_message(&panel.id, &self.message, self.message_json, lang) {
                Ok(action) => {
                    self.message_error = None;
                    self.message.clear();
                    self.act(card.id.clone(), action, names);
                }
                Err(why) => self.message_error = Some(why),
            }
        }
    }

    /// The outcome of the last action, at the top of the page: its icon and its words, said to a screen reader without
    /// moving the focus (a polite live region, WCAG 4.1.3). Before the first action, its place says there is none yet,
    /// in grey: the page does not move when it comes.
    fn banner(&self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        let (glyph, color, fill) = match &self.banner {
            Some(outcome) if outcome.succeeded() => (Some(icons::OK), colors.good, colors.surface),
            Some(_) => (Some(icons::ERROR), colors.critical, colors.surface),
            None => (None, colors.border, egui::Color32::TRANSPARENT),
        };
        Frame::new().fill(fill).stroke(Stroke::new(1.0, color)).corner_radius(CornerRadius::same(10)).inner_margin(Margin::symmetric(14, 10)).show(ui, |ui| {
            ui.set_min_width(ui.available_width());
            ui.horizontal(|ui| {
                let (Some(glyph), Some(outcome)) = (glyph, &self.banner) else {
                    // The place of an icon, then the words: those of an outcome start at the same place
                    ui.allocate_exact_size(egui::vec2(18.0, 18.0), egui::Sense::hover());
                    ui.label(egui::RichText::new(lang.pick("Aucune action pour l'instant.", "No action yet.")).color(colors.text_muted));
                    return;
                };
                icon(ui, glyph, 16.0, color);
                let said = ui.add(egui::Label::new(outcome.said(&self.place().0, lang)).wrap());
                ui.ctx().accesskit_node_builder(said.id, |node| node.set_live(Live::Polite));
            });
        });
        ui.add_space(12.0);
    }

    /// The dialog open, over the window: the window under it waits, Tab stays in it, Escape or a click beside it
    /// cancels.
    fn dialog(&mut self, ctx: &egui::Context, colors: &Colors) {
        let lang = self.lang();
        let Some(dialog) = self.dialog.as_mut() else {
            return;
        };
        let mut close = false;
        let mut send: Option<Act> = None;
        let frame = Frame::new().fill(colors.surface).stroke(Stroke::new(1.0, colors.border)).corner_radius(CornerRadius::same(12)).inner_margin(Margin::same(24));
        let modal = egui::Modal::new(egui::Id::new("cam-console.dialog")).frame(frame).show(ctx, |ui| {
            ui.set_max_width(440.0);
            match dialog {
                Dialog::Confirm { act, agents, focused } => {
                    let (agent, environment) = (act.names.agent.clone(), quoted(&act.names.environment, lang));
                    let (heading, said, confirm) = if act.action == Action::Stop {
                        let agents = number(*agents as f64, 0, lang);
                        (
                            lang.pick(&format!("Arrêter {environment} ?"), &format!("Stop {environment}?")).to_string(),
                            lang.pick(&format!("{environment} s'arrête avec ses agents ({agents}). Cela ne se défait pas."), &format!("{environment} stops with its agents ({agents}). This cannot be undone.")).to_string(),
                            lang.pick("Arrêter", "Stop"),
                        )
                    } else {
                        (
                            lang.pick(&format!("Retirer {agent} ?"), &format!("Remove {agent}?")).to_string(),
                            lang.pick(&format!("{agent} s'arrête et quitte {environment} à la frontière de tour. Cela ne se défait pas."), &format!("{agent} stops and leaves {environment} at the turn boundary. This cannot be undone.")).to_string(),
                            lang.pick("Retirer", "Remove"),
                        )
                    };
                    ui.heading(heading);
                    ui.add_space(8.0);
                    ui.label(said);
                    ui.add_space(16.0);
                    ui.horizontal(|ui| {
                        // Cancel first, with the focus: Enter at once does not remove, nor stop
                        let cancel = ui.add(egui::Button::new(lang.pick("Annuler", "Cancel")).min_size(egui::vec2(0.0, 32.0)));
                        give_focus(&cancel, focused);
                        close |= cancel.clicked();
                        let confirm = egui::Button::new(RichText::new(confirm).color(colors.on_accent)).fill(colors.critical).min_size(egui::vec2(0.0, 32.0));
                        if ui.add(confirm).clicked() {
                            send = Some(act.clone());
                            close = true;
                        }
                    });
                }
                Dialog::Create { environment, environment_name, name, error, focused } => {
                    ui.heading(lang.pick("Ajouter un environnement", "Add an environment"));
                    ui.add_space(8.0);
                    let asked = quoted(environment_name, lang);
                    ui.label(lang.pick(&format!("Le programme de {asked} le crée, s'il en crée."), &format!("The program of {asked} creates it, if it creates any.")));
                    ui.add_space(8.0);
                    let label = ui.label(lang.pick("Nom", "Name"));
                    let field = ui.add(text_field(ui, name, 392.0).id_salt("environment-name")).labelled_by(label.id);
                    give_focus(&field, focused);
                    if field.changed() {
                        *error = None;
                    }
                    field_error(ui, colors, error.as_deref());
                    ui.add_space(16.0);
                    // The ids of the buttons do not depend on the error above them
                    ui.scope_builder(egui::UiBuilder::new().id(egui::Id::new("cam-console.create-buttons")).layout(Layout::left_to_right(Align::Center)), |ui| {
                        close |= ui.add(egui::Button::new(lang.pick("Annuler", "Cancel")).min_size(egui::vec2(0.0, 32.0))).clicked();
                        let add = egui::Button::new(RichText::new(lang.pick("Ajouter", "Add")).color(colors.on_accent)).fill(colors.accent).min_size(egui::vec2(0.0, 32.0));
                        if ui.add(add).clicked() {
                            let written = name.trim().to_string();
                            if written.is_empty() {
                                *error = Some(lang.pick("Donne un nom à l'environnement.", "Give the environment a name.").to_string());
                            } else {
                                let names = Names { environment: environment_name.clone(), destination: written.clone(), ..Names::default() };
                                send = Some(Act { environment: environment.clone(), action: Action::Create { name: written }, names });
                                close = true;
                            }
                        }
                    });
                }
                Dialog::Add { environment, environment_name, types, agent_type, name, saved_state, errors, focused } => {
                    ui.heading(format!("{} {}", lang.pick("Ajouter un agent dans", "Add an agent to"), quoted(environment_name, lang)));
                    ui.add_space(8.0);
                    if types.is_empty() {
                        ui.label(RichText::new(lang.pick(&format!("{} n'accepte aucun type d'agent.", quoted(environment_name, lang)), &format!("{} accepts no agent type.", quoted(environment_name, lang)))).color(colors.text_muted));
                    }
                    let label = ui.label("Type");
                    ui.add_enabled_ui(!types.is_empty(), |ui| {
                        egui::ComboBox::from_id_salt("agent-type")
                            .selected_text(agent_type.as_str())
                            .width(392.0)
                            .show_ui(ui, |ui| {
                                for accepted in types.iter() {
                                    ui.selectable_value(agent_type, accepted.clone(), accepted);
                                }
                            })
                            .response
                            .labelled_by(label.id);
                    });
                    field_error(ui, colors, errors.agent_type.as_deref());
                    let label = ui.label(lang.pick("Nom", "Name"));
                    let field = ui.add(text_field(ui, name, 392.0).id_salt("agent-name")).labelled_by(label.id);
                    give_focus(&field, focused);
                    field_error(ui, colors, errors.name.as_deref());
                    let label = ui.label(lang.pick("État sauvegardé (JSON, facultatif)", "Saved state (JSON, optional)"));
                    ui.add(egui::TextEdit::multiline(saved_state).id_salt("agent-state").font(egui::TextStyle::Monospace).desired_rows(4).desired_width(392.0).margin(Margin::symmetric(8, 6))).labelled_by(label.id);
                    field_error(ui, colors, errors.saved_state.as_deref());
                    ui.add_space(16.0);
                    // The ids of the buttons do not depend on the errors above them
                    ui.scope_builder(egui::UiBuilder::new().id(egui::Id::new("cam-console.add-buttons")).layout(Layout::left_to_right(Align::Center)), |ui| {
                        close |= ui.add(egui::Button::new(lang.pick("Annuler", "Cancel")).min_size(egui::vec2(0.0, 32.0))).clicked();
                        let add = egui::Button::new(RichText::new(lang.pick("Ajouter", "Add")).color(colors.on_accent)).fill(colors.accent).min_size(egui::vec2(0.0, 32.0));
                        if ui.add_enabled(!types.is_empty(), add).clicked() {
                            match check_add(agent_type, name, saved_state, lang) {
                                Ok(action) => {
                                    let names = Names { environment: environment_name.clone(), agent: name.trim().to_string(), agent_type: agent_type.clone(), ..Names::default() };
                                    send = Some(Act { environment: environment.clone(), action, names });
                                    close = true;
                                }
                                Err(found) => *errors = found,
                            }
                        }
                    });
                }
            }
        });
        if close || modal.should_close() {
            self.dialog = None;
        }
        if let Some(act) = send {
            self.act(act.environment, act.action, act.names);
        }
    }

    /// One frame: take the last reading, then draw.
    pub fn draw(&mut self, ui: &mut Ui) {
        let outcomes = match &self.source {
            Source::Reader(reader) => reader.outcomes(),
            Source::Given(_) => Vec::new(),
        };
        for outcome in outcomes {
            self.take_outcome(outcome);
        }
        if let Source::Reader(reader) = &self.source
            && let Some(reading) = reader.latest()
        {
            self.dashboard.update(reading);
            self.read_at = Some(Instant::now());
            self.keep_selection();
        }
        ui.ctx().request_repaint_after(Duration::from_millis(250));
        let wanted = self.settings.theme.preference();
        if ui.ctx().options(|options| options.theme_preference) != wanted {
            ui.ctx().set_theme(wanted);
        }
        let colors = Colors::of_ui(ui);
        let narrow = ui.available_width() < NARROW;
        egui::Panel::top("header").exact_size(if narrow { 92.0 } else { 56.0 }).frame(Frame::new().fill(colors.surface).inner_margin(Margin::symmetric(20, 0)).stroke(Stroke::new(1.0, colors.border))).show(ui, |ui| self.header(ui, &colors, narrow));
        egui::Panel::left("sections").exact_size(220.0).resizable(false).show_separator_line(false).frame(Frame::new().fill(colors.nav_bg).inner_margin(Margin::same(12))).show(ui, |ui| self.nav(ui, &colors));
        let wide = ui.available_width() >= WIDE && matches!(self.page, Page::Overview | Page::Agents);
        egui::CentralPanel::default().frame(Frame::new().fill(colors.bg)).show(ui, |ui| {
            // The page, then the agent on its right: drawn in this order, Tab reaches them in the order they are read
            let whole = ui.max_rect();
            let split = if wide { whole.right() - AGENT_WIDTH } else { whole.right() };
            let page = egui::Rect::from_min_max(whole.min, egui::pos2(split, whole.bottom()));
            ui.scope_builder(egui::UiBuilder::new().max_rect(page), |ui| {
                Frame::new().inner_margin(Margin::symmetric(28, 24)).show(ui, |ui| {
                    self.banner(ui, &colors);
                    // The ids of the page do not depend on the banner above it: a control keeps its focus when it comes
                    ui.scope_builder(egui::UiBuilder::new().id(egui::Id::new("cam-console.page")), |ui| {
                        egui::ScrollArea::vertical().id_salt("page-scroll").auto_shrink([false, false]).show(ui, |ui| {
                            match self.page {
                                Page::Overview => self.overview(ui, &colors),
                                Page::Environments => self.environments_page(ui, &colors),
                                Page::Agents => self.agents_page(ui, &colors),
                                Page::Diagnostic => self.diagnostic(ui, &colors),
                            }
                            if !wide && matches!(self.page, Page::Overview | Page::Agents) {
                                ui.add_space(20.0);
                                card_frame(ui, &colors, false, "", |ui| self.inspector(ui, &colors));
                            }
                        });
                    });
                });
            });
            if wide {
                let agent = egui::Rect::from_min_max(egui::pos2(split, whole.top()), whole.max);
                ui.scope_builder(egui::UiBuilder::new().max_rect(agent), |ui| {
                    Frame::new().fill(colors.surface).inner_margin(Margin::same(24)).stroke(Stroke::new(1.0, colors.border)).show(ui, |ui| {
                        ui.set_min_size(ui.available_size());
                        egui::ScrollArea::vertical().id_salt("agent-scroll").show(ui, |ui| self.inspector(ui, &colors));
                    });
                });
            }
        });
        self.dialog(ui.ctx(), &colors);
        style::focus_ring(ui.ctx());
    }
}

impl eframe::App for ConsoleApp {
    fn ui(&mut self, ui: &mut egui::Ui, _frame: &mut eframe::Frame) {
        self.draw(ui);
    }

    fn save(&mut self, storage: &mut dyn eframe::Storage) {
        self.settings.save(storage);
    }
}

/// A name between the quotes of the language: « name » in French, "name" in English.
pub fn quoted(name: &str, lang: Lang) -> String {
    match lang {
        Lang::Fr => format!("« {name} »"),
        Lang::En => format!("\"{name}\""),
    }
}

/// The processes, counted in words.
fn processes(count: usize, lang: Lang) -> String {
    counted(count, lang, ("processus", "processus"), ("process", "processes"))
}

/// The agents, counted in words.
fn agents(count: usize, lang: Lang) -> String {
    counted(count, lang, ("agent", "agents"), ("agent", "agents"))
}

/// The counters of the transport an environment answers, with their names in words.
fn counter_labels(lang: Lang) -> [(&'static str, &'static str); 8] {
    [
        ("sent", lang.pick("Envoyés", "Sent")),
        ("received", lang.pick("Reçus", "Received")),
        ("delivered", lang.pick("Remis", "Delivered")),
        ("duplicates", lang.pick("Doublons écartés", "Duplicates dropped")),
        ("out_of_order", lang.pick("Arrivés dans le désordre", "Out of order")),
        ("lost", lang.pick("Perdus (comptés)", "Lost (counted)")),
        ("rejected", lang.pick("Refusés (illisibles)", "Rejected (unreadable)")),
        ("unknown_destination", lang.pick("Destinataire inconnu", "Unknown destination")),
    ]
}

/// A button of an action: its icon and its words, named by its words alone (the icon is drawn, not read); grey when the
/// action cannot be made, the reason written beside it.
pub fn action_button(ui: &mut Ui, glyph: icons::Icon, words: &str, enabled: bool) -> egui::Response {
    let response = ui.add_enabled(enabled, egui::Button::new((glyph.text(15.0), words)).min_size(egui::vec2(0.0, 32.0)));
    response.widget_info(|| WidgetInfo::labeled(WidgetType::Button, enabled, words));
    response
}

/// A button of an action drawn by its icon alone: named by its words for a screen reader, its tooltip shows them (or
/// more), grey or not; grey when the action cannot be made, the reason written beside it.
pub fn icon_button(ui: &mut Ui, glyph: icons::Icon, words: &str, tip: &str, enabled: bool) -> egui::Response {
    let response = ui.add_enabled(enabled, egui::Button::new(glyph.text(16.0)).min_size(egui::vec2(32.0, 32.0)));
    response.widget_info(|| WidgetInfo::labeled(WidgetType::Button, enabled, words));
    response.on_hover_text(tip).on_disabled_hover_text(tip)
}

/// A check box drawn square: with the round corners of the other controls, its box would be a circle, read as a radio
/// button.
pub fn check_box(ui: &mut Ui, check_box: egui::Checkbox<'_>, enabled: bool) -> egui::Response {
    ui.scope(|ui| {
        let widgets = &mut ui.visuals_mut().widgets;
        for widget in [&mut widgets.noninteractive, &mut widgets.inactive, &mut widgets.hovered, &mut widgets.active, &mut widgets.open] {
            widget.corner_radius = CornerRadius::same(3);
        }
        ui.add_enabled(enabled, check_box)
    })
    .inner
}

/// The focus given to a control when a dialog opens, asked again until it holds (the click that opened the dialog takes
/// it away in its frame).
pub fn give_focus(response: &egui::Response, given: &mut bool) {
    if *given {
        return;
    }
    if response.has_focus() {
        *given = true;
    } else {
        response.request_focus();
    }
}

/// What is wrong in a field, said in words under it (WCAG 3.3.1), in the colour of an error.
pub fn field_error(ui: &mut Ui, colors: &Colors, error: Option<&str>) {
    if let Some(error) = error {
        ui.label(RichText::new(error).color(colors.critical));
    }
}

/// A decorative icon, drawn: hidden from the screen readers, the word beside it says the same.
pub fn icon(ui: &mut Ui, icon: icons::Icon, size: f32, color: Color32) {
    let (rect, _) = ui.allocate_exact_size(egui::vec2(size + 2.0, size + 2.0), Sense::hover());
    ui.painter().text(rect.center(), egui::Align2::CENTER_CENTER, icon.glyph, FontId::new(size, egui::FontFamily::Name(icons::ICONS.into())), color);
}

/// A dot of a colour, beside a word.
fn dot_shape(ui: &mut Ui, color: Color32) {
    let (rect, _) = ui.allocate_exact_size(egui::vec2(10.0, 10.0), Sense::hover());
    ui.painter().circle_filled(rect.center(), 4.0, color);
}

/// A key of the legend: a square of a colour.
fn key(ui: &mut Ui, color: Color32) {
    let (rect, _) = ui.allocate_exact_size(egui::vec2(10.0, 10.0), Sense::hover());
    ui.painter().rect_filled(rect, CornerRadius::same(3), color);
}

/// The state of an agent: its icon and its word, never the colour alone (WCAG 1.4.1).
fn state_word(ui: &mut Ui, colors: &Colors, state: &AgentState, lang: Lang) {
    ui.horizontal(|ui| {
        match state {
            AgentState::Alive => dot_shape(ui, colors.st_active),
            AgentState::Transit => {
                icon(ui, icons::TRANSIT, 14.0, colors.st_transit);
            }
            AgentState::Dead | AgentState::Other(_) => {
                icon(ui, icons::DEAD, 14.0, colors.st_dead);
            }
        }
        ui.label(RichText::new(state.word(lang)).color(colors.text_muted));
    });
}

/// The agents of an environment by state, as a bar, named in words for the screen readers.
fn state_bar(ui: &mut Ui, colors: &Colors, (alive, transit, dead): (usize, usize, usize), lang: Lang) {
    let total = (alive + transit + dead).max(1) as f32;
    let (rect, response) = ui.allocate_exact_size(egui::vec2(ui.available_width(), 8.0), Sense::hover());
    let mut left = rect.left();
    for (count, color) in [(alive, colors.st_active), (transit, colors.st_transit), (dead, colors.st_dead)] {
        if count == 0 {
            continue;
        }
        let width = rect.width() * count as f32 / total;
        let part = egui::Rect::from_min_max(egui::pos2(left, rect.top()), egui::pos2(left + width - 2.0, rect.bottom()));
        ui.painter().rect_filled(part, CornerRadius::same(4), color);
        left += width;
    }
    let said = format!("{}, {}, {}", counted(alive, lang, ("vivant", "vivants"), ("alive", "alive")), counted(transit, lang, ("en transit", "en transit"), ("in transit", "in transit")), counted(dead, lang, ("mort", "morts"), ("dead", "dead")));
    response.widget_info(|| WidgetInfo::labeled(WidgetType::Label, true, &said));
}

/// The small chart of a rate over the last minute, its last value marked; named in words for the screen readers.
fn sparkline(ui: &mut Ui, colors: &Colors, values: &[f64], label: &str, lang: Lang) {
    let (rect, response) = ui.allocate_exact_size(egui::vec2(ui.available_width(), 26.0), Sense::hover());
    if values.len() >= 2 {
        let (low, high) = values.iter().fold((f64::MAX, f64::MIN), |(low, high), value| (low.min(*value), high.max(*value)));
        let span = (high - low).max(1.0);
        let points: Vec<egui::Pos2> =
            values.iter().enumerate().map(|(index, value)| egui::pos2(rect.left() + rect.width() * index as f32 / (values.len() - 1) as f32, rect.bottom() - 3.0 - (rect.height() - 6.0) * ((value - low) / span) as f32)).collect();
        ui.painter().add(egui::Shape::line(points.clone(), Stroke::new(2.0, colors.text_muted)));
        if let Some(last) = points.last() {
            ui.painter().circle_filled(*last, 3.0, colors.accent_2);
        }
        let said = format!("{label} {} : {} {} {}", lang.pick("sur la dernière minute", "over the last minute"), number(low, 0, lang), lang.pick("à", "to"), number(high, 0, lang));
        response.widget_info(|| WidgetInfo::labeled(WidgetType::Label, true, &said));
    }
}

/// A card: its frame, its content, clickable when it has a name (a screen reader reads that name); true when clicked.
fn card_frame(ui: &mut Ui, colors: &Colors, selected: bool, name: &str, content: impl FnOnce(&mut Ui)) -> bool {
    // The border and the margin keep one width: the thicker border of a chosen card does not move its content
    let (stroke, margin) = if selected { (Stroke::new(2.0, colors.select), 13) } else { (Stroke::new(1.0, colors.border), 14) };
    // The height of its row, less its margins and its border: the cards of a row end on one line
    let row = ui.data(|data| data.get_temp::<f32>(egui::Id::new(ROW_HEIGHT))).unwrap_or(0.0);
    let inner = Frame::new().fill(colors.surface).stroke(stroke).corner_radius(CornerRadius::same(10)).inner_margin(Margin::same(margin)).show(ui, |ui| {
        ui.set_min_width(ui.available_width());
        ui.set_min_height((row - 2.0 * (f32::from(margin) + stroke.width)).max(0.0));
        // Not justified: a label that wraps keeps its spacing
        ui.with_layout(Layout::top_down(Align::Min), content);
    });
    if name.is_empty() {
        return false;
    }
    let response = ui.interact(inner.response.rect, ui.id().with(("card", name)), Sense::click()).on_hover_cursor(egui::CursorIcon::PointingHand);
    response.widget_info(|| WidgetInfo::selected(WidgetType::SelectableLabel, true, selected, name));
    if response.hovered() && !selected {
        ui.painter().rect_stroke(inner.response.rect, CornerRadius::same(10), Stroke::new(1.0, colors.accent), StrokeKind::Inside);
    }
    response.clicked()
}

/// The height of the row of cards being drawn, for its cards (0 outside a grid).
const ROW_HEIGHT: &str = "cam-console.row-height";

/// A field on one line, as tall as the lists and the buttons beside it.
pub fn text_field<'t>(ui: &Ui, text: &'t mut String, width: f32) -> egui::TextEdit<'t> {
    egui::TextEdit::singleline(text).desired_width(width).min_size(egui::vec2(0.0, ui.spacing().interact_size.y)).margin(Margin::symmetric(8, 4)).vertical_align(Align::Center)
}

/// The height of the tallest of these texts, in the body font, wrapped at the width left in the ui.
fn tallest_text(ui: &Ui, texts: &[String]) -> f32 {
    let font = egui::TextStyle::Body.resolve(ui.style());
    let width = ui.available_width();
    ui.ctx().fonts_mut(|fonts| texts.iter().map(|text| fonts.layout(text.clone(), font.clone(), Color32::PLACEHOLDER, width).size().y).fold(0.0, f32::max))
}

/// Facts side by side, each one whole and in its colour: one that does not fit goes to the next line rather than being
/// cut. A separator stands between two facts of the same line only.
fn fact_lines(ui: &mut Ui, colors: &Colors, facts: &[(String, Color32)]) {
    const SEPARATOR: &str = " · ";
    let font = egui::TextStyle::Body.resolve(ui.style());
    let width = ui.available_width();
    let mut lines: Vec<LayoutJob> = Vec::new();
    for (fact, color) in facts {
        let added = |line: Option<&LayoutJob>| {
            let mut job = line.cloned().unwrap_or_default();
            job.wrap.max_width = f32::INFINITY;
            if line.is_some() {
                job.append(SEPARATOR, 0.0, TextFormat::simple(font.clone(), colors.text_muted));
            }
            job.append(fact, 0.0, TextFormat::simple(font.clone(), *color));
            job
        };
        let longer = added(lines.last());
        if !lines.is_empty() && ui.ctx().fonts_mut(|fonts| fonts.layout_job(longer.clone()).size().x) <= width {
            lines.pop();
            lines.push(longer);
        } else {
            lines.push(added(None));
        }
    }
    for line in lines {
        ui.add(egui::Label::new(line).extend());
    }
}

/// Items in rows of cards as wide as the page allows, at least `min_width` each; the cards of a row take the height of
/// the tallest one (kept from the frame before). The value one card returned when clicked.
fn grid<T, R>(ui: &mut Ui, id: &str, items: &[T], min_width: f32, mut draw: impl FnMut(&mut Ui, &T) -> Option<R>) -> Option<R> {
    let gap = 16.0;
    let mut columns = (((ui.available_width() + gap) / (min_width + gap)).floor() as usize).max(1);
    // Full rows when the items fit in a few: no tile left alone on its row (four tiles: 4, or 2 and 2, never 3 and 1)
    if items.len() <= 6 && columns < items.len() {
        while columns > 1 && !items.len().is_multiple_of(columns) {
            columns -= 1;
        }
    }
    let mut result = None;
    for (row, chunk) in items.chunks(columns).enumerate() {
        let height_id = ui.id().with((id, "row", row));
        let height: f32 = ui.data(|data| data.get_temp(height_id)).unwrap_or(0.0);
        ui.data_mut(|data| data.insert_temp(egui::Id::new(ROW_HEIGHT), height));
        let mut tallest = 0.0_f32;
        ui.columns(columns, |cells| {
            for (cell, item) in cells.iter_mut().zip(chunk) {
                let top = cell.min_rect().top();
                if let Some(value) = draw(cell, item) {
                    result = Some(value);
                }
                tallest = tallest.max(cell.min_rect().bottom() - top);
            }
        });
        // A row taller than the frame before (a card that grew): its cards take the new height at the next frame
        if (tallest - height).abs() > 0.5 {
            ui.ctx().request_repaint();
        }
        ui.data_mut(|data| data.insert_temp(height_id, tallest));
        ui.add_space(gap - ui.spacing().item_spacing.y);
    }
    ui.data_mut(|data| data.insert_temp(egui::Id::new(ROW_HEIGHT), 0.0_f32));
    result
}
