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

//! The window of the wanderers: the environments of a namespace as zones, their agents as dots at the place they
//! publish, moving at each reading. A wanderer under the pointer, or carried, stands still where it is drawn (held
//! again at each reading). An agent dragged to another zone moves there (the action move of the administration
//! channel), and a wanderer lands at the point where it is dropped (its place sent to it once it came); the panel on
//! the right opens or closes the walls of the wanderers, saves the namespace to a scenario file and loads one back,
//! moves an agent from the keyboard (it keeps its place), lists the agents of a zone in buttons, adds a wanderer and
//! removes an agent. The actions, their outcomes and their words are those of the console.

use crate::scenario::{Job, LoadPlan, Scenario, Step};
use crate::scene::{CATCH_RADIUS, Carried, DOT_RADIUS, Dot, Dropped, HEADER, INSET, LANDING_READINGS, Landed, Landing, Positions, Scene, Walls, WanderersReading, WanderersSurvey, Zone, hold_message, row_in, tag_above, walls_message, walls_of};
use cam_console::app::{Settings, action_button, check_box, field_error, give_focus, icon, quoted, text_field};
use cam_console::icons::{self, Icon};
use cam_console::model::{AgentState, Dashboard, Lang, Reading, Role, check_add, counted, number, said};
use cam_console::reader::{Act, Action, Command, Names, Outcome, Reader, ReaderConfig};
use cam_console::style::{self, Colors};
use cam_protocol::action::{self, Aim};
use eframe::egui::accesskit::Live;
use eframe::egui::{self, Align, Align2, CornerRadius, FontId, Frame, Id, Layout, Margin, Painter, Rect, RichText, Sense, Stroke, StrokeKind, Ui, UiBuilder, Vec2, WidgetInfo, WidgetType, pos2, vec2};
use serde_json::json;
use std::collections::HashSet;
use std::path::PathBuf;
use std::sync::Arc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::Duration;

/// The type of the agents the window adds: the wanderer of the example Wanderers.
pub const WANDERER: &str = "Wanderer";

/// The time between the starts of two readings. Against Wanderers a reading awaits the turns of the environments, about
/// 60 ms, so the next starts at once: about sixteen readings a second, each drawn as it comes.
pub const PERIOD: Duration = Duration::from_millis(50);

/// The file of the scenario proposed, in the folder where the window runs.
pub const SCENARIO_FILE: &str = "scenario.json";

/// The icon of the button that saves a scenario: an export, the arrow that goes out.
const EXPORT: Icon = Icon { name: "upload", glyph: '\u{e19e}' };

/// The icon of the button that loads one: an import, the arrow that comes in.
const IMPORT: Icon = Icon { name: "download", glyph: '\u{e0b2}' };

/// The width of the panel on the right.
const PANEL_WIDTH: f32 = 320.0;

/// The width of the controls of the panel.
const CONTROL_WIDTH: f32 = PANEL_WIDTH - 48.0;

/// Where the readings come from: the reader thread, or readings given by a test (the commands are then kept).
pub enum Source {
    /// The reader thread, with the survey of the window.
    Reader(Reader<WanderersSurvey>),
    /// Readings given; the commands the window sends are recorded.
    Given(Vec<Command>),
}

/// What the banner says: the outcome of an action, or why a drop was refused.
struct Banner {
    /// The words.
    text: String,
    /// True when the action was made.
    succeeded: bool,
}

/// The window.
pub struct WanderersApp {
    settings: Settings,
    source: Source,
    dashboard: Dashboard,
    positions: Positions,
    /// The map of the last frame, for the panel drawn after it.
    scene: Scene,
    /// True when the map no longer moves: the readings are let go, the system runs on (WCAG 2.2.2).
    frozen: bool,
    /// The agent under the pointer or dragged, by its zone and its id, and the place where it is held: drawn there
    /// until the pointer leaves it, so that a hand catches it; a wanderer is held there at each reading.
    held: Option<((String, String), (f64, f64))>,
    /// What the wanderers say of their walls.
    walls: Walls,
    /// The walls asked of them, open or not, shown until a reading says it, and the readings left to wait for it.
    walls_asked: Option<(bool, u32)>,
    /// The wanderers dropped, drawn where they were dropped until a reading shows them there.
    landings: Vec<Landing>,
    /// The zone chosen, by id.
    zone: Option<String>,
    /// The agent chosen in it, by id.
    agent: Option<String>,
    /// The destination chosen for the agent chosen.
    destination: Option<String>,
    /// The name of the wanderer to add, proposed until it is written, and what is wrong in it.
    name: String,
    name_written: bool,
    name_error: Option<String>,
    /// The name of the zone to create, proposed until it is written, and what is wrong in it.
    zone_name: String,
    zone_name_written: bool,
    zone_name_error: Option<String>,
    /// The environments of the actions asked whose outcome has not come yet.
    pending: HashSet<String>,
    banner: Option<Banner>,
    /// The removal of an agent, or the stop of a zone, to confirm, and the focus given to Cancel at its first frame.
    removal: Option<(Act, bool)>,
    /// The file of the scenario, as written in its field, and what is wrong in it.
    file: String,
    file_error: Option<String>,
    /// The saving or the loading under way: the other actions wait for its end.
    job: Option<Job>,
    /// The last reading, frozen map or not: a saving or a loading starts from what runs now.
    latest: Option<Reading>,
    /// Raised for the states of the agents at the next reading; the survey lowers it.
    states_wanted: Arc<AtomicBool>,
    /// The loading to confirm, and the focus given to Cancel at its first frame.
    loading: Option<(LoadPlan, bool)>,
}

/// The map being drawn: where, what it shows, the agent carried, and the zone and the id of the agent held.
struct Map<'a> {
    painter: &'a Painter,
    colors: &'a Colors,
    scene: &'a Scene,
    carried: Option<&'a Carried>,
    held: Option<&'a (String, String)>,
}

/// What the pointer asked of the map in a frame: a zone or an agent chosen, an agent dropped, where it lands.
#[derive(Default)]
struct Asked {
    chosen: Option<(String, Option<String>)>,
    dropped: Option<Dropped>,
    landing: Option<Landing>,
}

impl WanderersApp {
    /// The window with its settings and its source of readings; the readings given are taken at once.
    pub fn new(cc: &eframe::CreationContext<'_>, settings: Settings, source: Source, readings: Vec<WanderersReading>) -> Self {
        style::install(&cc.egui_ctx);
        cc.egui_ctx.set_theme(settings.theme.preference());
        let mut app = Self {
            settings,
            source,
            dashboard: Dashboard::default(),
            positions: Positions::new(),
            scene: Scene::default(),
            frozen: false,
            held: None,
            walls: Walls::new(),
            walls_asked: None,
            landings: Vec::new(),
            zone: None,
            agent: None,
            destination: None,
            name: String::new(),
            name_written: false,
            name_error: None,
            zone_name: String::new(),
            zone_name_written: false,
            zone_name_error: None,
            pending: HashSet::new(),
            banner: None,
            removal: None,
            file: SCENARIO_FILE.into(),
            file_error: None,
            job: None,
            latest: None,
            states_wanted: Arc::new(AtomicBool::new(false)),
            loading: None,
        };
        for reading in readings {
            app.take_reading(reading);
        }
        app
    }

    /// The window reading what its settings name, a namespace of the machine or a URL, a reading every [`PERIOD`].
    pub fn from_settings(cc: &eframe::CreationContext<'_>, settings: Settings) -> Self {
        let config = ReaderConfig { period: PERIOD, timeout: Duration::from_secs(1), ..ReaderConfig::of_text(&settings.namespace) };
        Self::with_reader(cc, settings, config)
    }

    /// The window with a reader of its own (a rendezvous folder of a test).
    pub fn with_reader(cc: &eframe::CreationContext<'_>, settings: Settings, config: ReaderConfig) -> Self {
        let survey = WanderersSurvey::waking(cc.egui_ctx.clone());
        let states_wanted = survey.states_wanted();
        let mut app = Self::new(cc, settings, Source::Reader(Reader::spawn_with(config, survey)), Vec::new());
        app.states_wanted = states_wanted;
        app
    }

    /// True when the states of the agents are asked for the next reading.
    pub fn states_asked(&self) -> bool {
        self.states_wanted.load(Ordering::SeqCst)
    }

    /// The commands sent, when the readings were given (the tests).
    pub fn commands(&self) -> &[Command] {
        match &self.source {
            Source::Given(commands) => commands,
            Source::Reader(_) => &[],
        }
    }

    /// Take a reading (the reader gives it, or a test): the wanderers dropped get their place once they came, frozen or
    /// not; the walls asked are shown until it says them; a saving or a loading goes on; the map moves, and the
    /// wanderer under the pointer is held where it is drawn, unless the map is frozen.
    pub fn take_reading(&mut self, reading: WanderersReading) {
        let frozen = self.frozen;
        let mut places = Vec::new();
        // An ended landing stays drawn while the map is frozen: the map shows the reading it froze on
        self.landings.retain_mut(|landing| match landing.on_reading(&reading) {
            Landed::Waits => true,
            Landed::Sends(act) => {
                places.push(act);
                true
            }
            Landed::Done => frozen,
        });
        for place in places {
            self.send(Command::Act(place));
        }
        if let Some((open, left)) = self.walls_asked {
            let (opened, of) = walls_of(&reading.walls);
            let said = of > 0 && opened == if open { of } else { 0 };
            self.walls_asked = (!said && left > 1).then_some((open, left - 1));
        }
        if let Some(step) = self.job.as_mut().map(|job| job.on_reading(&reading)) {
            self.follow(step);
        }
        self.latest = Some(reading.reading.clone());
        // On a frozen map the place drawn is an old one: a wanderer held there would jump to it
        if self.frozen {
            return;
        }
        self.hold(&reading);
        self.dashboard.update(reading.reading);
        self.positions = reading.positions;
        self.walls = reading.walls;
    }

    /// The wanderer under the pointer, or carried, alive in its zone: held where it is drawn, until half a second after
    /// the last reading that holds it.
    fn hold(&mut self, reading: &WanderersReading) {
        let Some(((environment, agent), place)) = self.held.clone() else {
            return;
        };
        let Some((zone, row)) = row_in(&reading.reading, &environment, &agent) else {
            return;
        };
        if row.state != AgentState::Alive || row.type_name.as_deref() != Some(WANDERER) {
            return;
        }
        // Said nowhere: the pointer that passes asks nothing of a zone that only reads
        if !self.zone_acts(&environment) {
            return;
        }
        let names = Names { environment: zone.to_string(), agent: row.name.clone(), ..Names::default() };
        self.send(Command::Act(Act { environment, action: Action::Send { agent, content: hold_message(place) }, names }));
    }

    /// True when the console may act in a zone, whatever waits there.
    fn zone_acts(&self, environment: &str) -> bool {
        self.dashboard.cards(self.lang()).iter().any(|card| card.id == environment && card.role == Role::Act)
    }

    /// Open the walls of every wanderer alive that tells them, or close them: a message to each, in the zones where the
    /// console may act. The box shows what was asked until a reading says it.
    fn ask_walls(&mut self, open: bool) {
        let Some(reading) = self.dashboard.reading() else {
            return;
        };
        let mut acts: Vec<Act> = self
            .walls
            .keys()
            .filter_map(|(environment, agent)| {
                let (zone, row) = row_in(reading, environment, agent).filter(|(_, row)| row.state == AgentState::Alive && self.zone_acts(environment))?;
                let names = Names { environment: zone.to_string(), agent: row.name.clone(), ..Names::default() };
                Some(Act { environment: environment.clone(), action: Action::Send { agent: agent.clone(), content: walls_message(open) }, names })
            })
            .collect();
        acts.sort_by(|left, right| (&left.environment, &left.names.agent).cmp(&(&right.environment, &right.names.agent)));
        for act in acts {
            self.send(Command::Act(act));
        }
        self.walls_asked = Some((open, LANDING_READINGS));
    }

    /// Take the outcome of an action (the reader gives it, or a test): the banner says it, the actions of its zone can
    /// be made again; an agent moved stays chosen in its destination, an agent removed is chosen no more. An action of
    /// a saving or a loading goes to it, said once it ends.
    pub fn take_outcome(&mut self, outcome: Outcome) {
        if let Some(step) = self.job.as_mut().and_then(|job| job.on_outcome(&outcome)) {
            self.follow(step);
            return;
        }
        // A message of the window (the place of a wanderer dropped, a hold, the walls): said when it could not be sent
        if let Action::Send { agent, .. } = &outcome.act.action {
            if !outcome.succeeded() {
                self.landings.retain(|landing| &landing.agent != agent);
                let namespace = self.namespace();
                self.banner = Some(Banner { text: outcome.said(&namespace, self.lang()), succeeded: false });
            }
            return;
        }
        self.pending.remove(&outcome.act.environment);
        if outcome.succeeded() {
            match &outcome.act.action {
                Action::Move { agent, to } => self.choose(to.clone(), Some(agent.clone())),
                Action::Remove { agent } if self.agent.as_deref() == Some(agent.as_str()) => self.agent = None,
                Action::Add { .. } => self.name_written = false,
                Action::Create { .. } => self.zone_name_written = false,
                Action::Stop if self.zone.as_deref() == Some(outcome.act.environment.as_str()) => {
                    self.zone = None;
                    self.agent = None;
                }
                _ => {}
            }
        } else if let Action::Move { agent, .. } = &outcome.act.action {
            // Not moved: drawn where it is
            self.landings.retain(|landing| &landing.agent != agent);
        }
        let namespace = self.namespace();
        self.banner = Some(Banner { text: outcome.said(&namespace, self.lang()), succeeded: outcome.succeeded() });
    }

    fn lang(&self) -> Lang {
        self.settings.lang
    }

    /// The namespace read.
    fn namespace(&self) -> String {
        self.dashboard.reading().map_or_else(|| self.settings.namespace.clone(), |reading| reading.namespace.clone())
    }

    fn send(&mut self, command: Command) {
        match &mut self.source {
            Source::Reader(reader) => reader.send(command),
            Source::Given(commands) => commands.push(command),
        }
    }

    /// True when the actions of an environment wait: for the outcome of one of them, or for the end of a saving or a
    /// loading.
    fn busy(&self, environment: &str) -> bool {
        self.job.is_some() || self.pending.contains(environment)
    }

    /// What a saving or a loading does next: the states asked, its actions sent, its file written, or its end said.
    fn follow(&mut self, mut step: Step) {
        loop {
            step = match step {
                Step::Waits => return,
                Step::AskStates => {
                    self.states_wanted.store(true, Ordering::SeqCst);
                    return;
                }
                Step::Sends(acts) => {
                    for act in acts {
                        self.send(Command::Act(act));
                    }
                    return;
                }
                Step::Writes(scenario, path) => {
                    let result = scenario.write(&path);
                    match self.job.as_mut() {
                        Some(job) => job.written(result),
                        None => return,
                    }
                }
                Step::Ends(text, succeeded) => {
                    self.job = None;
                    self.banner = Some(Banner { text, succeeded });
                    return;
                }
            };
        }
    }

    /// The file written in its field, or none, said under it.
    fn file_path(&mut self) -> Option<PathBuf> {
        let file = self.file.trim();
        if file.is_empty() {
            self.file_error = Some(self.lang().pick("Nomme le fichier.", "Name the file.").to_string());
            return None;
        }
        Some(PathBuf::from(file))
    }

    /// Save the namespace to the file of the field.
    fn save(&mut self) {
        let Some(path) = self.file_path() else {
            return;
        };
        let Some(reading) = self.latest.as_ref() else {
            return;
        };
        let (job, step) = Job::save(path, reading, self.settings.lang);
        self.job = Some(job);
        self.follow(step);
    }

    /// Read the scenario of the file of the field: the loading to confirm, or why not in the banner.
    fn load(&mut self) {
        let lang = self.lang();
        let Some(path) = self.file_path() else {
            return;
        };
        let Some(reading) = self.latest.as_ref() else {
            return;
        };
        match Scenario::read(&path) {
            Err(error) => self.banner = Some(Banner { text: error.said(lang), succeeded: false }),
            Ok(scenario) => {
                let plan = LoadPlan::of(&scenario, reading);
                if plan.found.is_empty() {
                    let names = plan.missing.iter().map(|environment| quoted(&environment.name, lang)).collect::<Vec<_>>().join(", ");
                    let text = lang.pick(&format!("Aucune zone de ce scénario n'existe ici : {names}."), &format!("No zone of this scenario exists here: {names}.")).to_string();
                    self.banner = Some(Banner { text, succeeded: false });
                } else {
                    self.loading = Some((plan, false));
                }
            }
        }
    }

    /// Ask an action of an environment; its other actions wait for its outcome.
    fn act(&mut self, act: Act) {
        self.pending.insert(act.environment.clone());
        self.send(Command::Act(act));
    }

    /// What a drop, or the button Move, does: the move asked, or why not in the banner.
    fn drop_agent(&mut self, dropped: Dropped) {
        match dropped {
            Dropped::Stays => {}
            Dropped::Moves(act) => self.act(act),
            Dropped::Refused(why) => self.banner = Some(Banner { text: why, succeeded: false }),
        }
    }

    /// Choose a zone, and an agent in it.
    fn choose(&mut self, zone: String, agent: Option<String>) {
        if self.zone.as_deref() != Some(zone.as_str()) {
            self.name_written = false;
            self.name_error = None;
        }
        if self.agent != agent {
            self.destination = None;
        }
        self.zone = Some(zone);
        self.agent = agent;
    }

    /// The header: the name of the window, what is read, and the button that freezes the map.
    fn header(&mut self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        let namespace = quoted(&self.namespace(), lang);
        let (color, state) = match self.dashboard.reading() {
            None => (colors.text_muted, lang.pick(&format!("Lecture de {namespace}…"), &format!("Reading {namespace}…")).to_string()),
            Some(reading) if reading.error.is_some() => (colors.critical, lang.pick(&format!("{namespace} inaccessible"), &format!("{namespace} not reachable")).to_string()),
            Some(reading) => {
                let agents: usize = reading.environments.iter().map(|environment| environment.agent_count()).sum();
                let environments = counted(reading.environments.len(), lang, ("environnement", "environnements"), ("environment", "environments"));
                let agents = counted(agents, lang, ("agent", "agents"), ("agent", "agents"));
                let network = reading.network.as_ref().map_or_else(String::new, |network| format!("{network} · "));
                (colors.text_muted, format!("{network}{namespace} · {environments} · {agents}"))
            }
        };
        ui.horizontal_centered(|ui| {
            ui.heading(lang.pick("Errants", "Wanderers"));
            ui.add_space(16.0);
            ui.label(RichText::new(state).color(color));
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                let words = lang.pick("Figer l'affichage", "Freeze the display");
                // A button that stays pressed while the map is frozen: its words and its icon do not change
                let response = ui.add(egui::Button::selectable(self.frozen, (icons::PAUSE.text(15.0), words)).min_size(vec2(0.0, 32.0)));
                response.widget_info(|| WidgetInfo::selected(WidgetType::Button, true, self.frozen, words));
                if response.clicked() {
                    self.frozen = !self.frozen;
                }
                if self.frozen {
                    ui.label(RichText::new(lang.pick("Affichage figé : le système continue.", "Display frozen: the system runs on.")).color(colors.text_muted));
                }
            });
        });
    }

    /// The outcome of the last action, or why a drop was refused, announced to the screen readers (WCAG 4.1.3).
    fn banner(&self, ui: &mut Ui, colors: &Colors) {
        // Before the first action, its place says there is none yet, in grey: the map does not move when it comes, and
        // a wanderer dropped stays under the pointer
        let (glyph, color, fill, text) = match &self.banner {
            Some(banner) if banner.succeeded => (Some(icons::OK), colors.good, colors.surface, banner.text.as_str()),
            Some(banner) => (Some(icons::ERROR), colors.critical, colors.surface, banner.text.as_str()),
            None => (None, colors.border, egui::Color32::TRANSPARENT, self.lang().pick("Aucune action pour l'instant.", "No action yet.")),
        };
        Frame::new().fill(fill).stroke(Stroke::new(1.0, color)).corner_radius(CornerRadius::same(10)).inner_margin(Margin::symmetric(14, 10)).show(ui, |ui| {
            ui.set_min_width(ui.available_width());
            ui.horizontal(|ui| {
                let Some(glyph) = glyph else {
                    // The place of an icon, then the words: those of an outcome start at the same place
                    ui.allocate_exact_size(vec2(18.0, 18.0), Sense::hover());
                    ui.label(RichText::new(text).color(colors.text_muted));
                    return;
                };
                icon(ui, glyph, 16.0, color);
                let said = ui.add(egui::Label::new(text).wrap());
                ui.ctx().accesskit_node_builder(said.id, |node| node.set_live(Live::Polite));
            });
        });
        ui.add_space(12.0);
    }

    /// The map: a zone per environment, a dot per agent; a dot dragged to a zone that accepts its type moves there.
    fn map(&mut self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        let area = ui.available_rect_before_wrap();
        ui.allocate_rect(area, Sense::hover());
        // The agent held stays where the pointer found it, as long as it is in the same zone: drawn there in this frame
        // already, so that the pointer stays on it though a reading moved it
        let held = self.touched(ui.ctx());
        let mut positions = self.positions.clone();
        if let Some((key, place)) = &held
            && let Some(position) = positions.get_mut(key)
        {
            *position = *place;
        }
        let mut scene = Scene::of(&self.dashboard, &positions, area, lang);
        for landing in &self.landings {
            scene.land(&landing.agent, &landing.onto, landing.place);
        }
        let painter = ui.painter_at(area);
        if scene.zones.is_empty() {
            self.no_zone(ui, colors, area);
            self.scene = scene;
            return;
        }
        let carried = egui::DragAndDrop::payload::<Carried>(ui.ctx());
        let map = Map { painter: &painter, colors, scene: &scene, carried: carried.as_deref(), held: held.as_ref().map(|(key, _)| key) };
        let mut asked = Asked::default();
        for zone in &scene.zones {
            self.zone_of_map(ui, &map, zone, &mut asked);
        }
        let Asked { chosen, dropped, landing } = asked;
        self.scene = scene;
        self.held = held;
        if let Some(landing) = landing {
            self.landings.retain(|landed| landed.agent != landing.agent);
            self.landings.push(landing);
        }
        if let Some((zone, agent)) = chosen {
            self.choose(zone, agent);
        }
        if let Some(dropped) = dropped {
            self.drop_agent(dropped);
        }
    }

    /// The map without a zone: why, in words.
    fn no_zone(&self, ui: &mut Ui, colors: &Colors, area: Rect) {
        let lang = self.lang();
        let namespace = self.namespace();
        let empty = match self.dashboard.reading().and_then(|reading| reading.error.as_ref()) {
            Some(error) => said(error, &namespace, lang),
            None if self.dashboard.reading().is_none() => String::new(),
            None => lang
                .pick(&format!("Aucun environnement dans « {namespace} ». Lance l'exemple Wanderers (Examples/17-wanderers/README.md)."), &format!("No environment in \"{namespace}\". Start the example Wanderers (Examples/17-wanderers/README.md)."))
                .to_string(),
        };
        ui.scope_builder(UiBuilder::new().max_rect(area.shrink(40.0)).layout(Layout::top_down(Align::Center)), |ui| ui.add(egui::Label::new(RichText::new(empty).color(colors.text_muted)).wrap()));
    }

    /// A zone of the map with its dots: a button that chooses it, the place where an agent is dropped.
    fn zone_of_map(&self, ui: &Ui, map: &Map, zone: &Zone, asked: &mut Asked) {
        let lang = self.lang();
        let response = ui.interact(zone.rect, Id::new(("cam-wanderers.zone", zone.card.id.as_str())), Sense::click());
        let mut said = vec![zone.card.name.clone(), counted(zone.card.agents, lang, ("agent", "agents"), ("agent", "agents"))];
        if zone.card.paused {
            said.push(lang.pick("en pause", "paused").to_string());
        }
        response.widget_info(|| WidgetInfo::labeled(WidgetType::Button, true, said.join(", ")));
        if response.clicked() {
            asked.chosen = Some((zone.card.id.clone(), None));
        }
        if let Some(released) = response.dnd_release_payload::<Carried>() {
            self.released(ui, map, zone, &released, asked);
        }
        let lit = map.carried.is_some_and(|carried| map.scene.accepts(carried, &zone.card.id, self.busy(&carried.environment), lang));
        let chose = map.carried.is_none() && self.zone.as_deref() == Some(zone.card.id.as_str());
        self.paint_zone(map.painter, map.colors, zone, &said[1..].join(", "), lit, chose);
        // The agent held is drawn last, over the others: one walking under the pointer goes under it, and the
        // pointer keeps the one it caught
        let mut dots: Vec<&Dot> = zone.dots.iter().collect();
        dots.sort_by_key(|dot| map.held.is_some_and(|(environment, agent)| environment == &zone.card.id && agent == &dot.id));
        for dot in dots {
            if self.dot(ui, map.painter, map.colors, zone, dot) {
                asked.chosen = Some((zone.card.id.clone(), Some(dot.id.clone())));
            }
        }
    }

    /// An agent dropped on a zone: a wanderer lands at the point where it is dropped, in another zone or in its own; an
    /// agent of another type keeps its place.
    fn released(&self, ui: &Ui, map: &Map, zone: &Zone, released: &Carried, asked: &mut Asked) {
        let scene = map.scene;
        let drop = scene.dropped(released, &zone.card.id, self.busy(&released.environment), self.lang());
        let wanderer = scene.dot(&released.environment, &released.agent).is_some_and(|(_, dot)| dot.type_name.as_deref() == Some(WANDERER));
        let lands = match &drop {
            Dropped::Moves(_) => true,
            Dropped::Stays => released.environment == zone.card.id,
            Dropped::Refused(_) => false,
        };
        if lands
            && wanderer
            && let Some(point) = ui.ctx().pointer_interact_pos()
        {
            asked.landing = scene.landing(released, &zone.card.id, point);
        }
        asked.dropped = Some(drop);
    }

    /// The agent dragged, or else under the pointer, as egui found it from the frame before, at the start of this one:
    /// by its zone and its id, and the place where it was drawn there, where the pointer found it.
    fn touched(&self, ctx: &egui::Context) -> Option<((String, String), (f64, f64))> {
        let dots = || self.scene.zones.iter().flat_map(|zone| zone.dots.iter().map(move |dot| (zone, dot)));
        ctx.interaction_snapshot(|snapshot| {
            let (zone, dot) = dots().find(|(_, dot)| snapshot.dragged == Some(dot_id(&dot.id))).or_else(|| dots().find(|(_, dot)| snapshot.hovered.contains(&dot_id(&dot.id))))?;
            Some(((zone.card.id.clone(), dot.id.clone()), dot.position?))
        })
    }

    /// A zone drawn: its name, its agents counted, « Déposer ici » when the agent dragged can go there, the words of the
    /// agents without a place.
    fn paint_zone(&self, painter: &Painter, colors: &Colors, zone: &Zone, count: &str, lit: bool, chose: bool) {
        let lang = self.lang();
        let stroke = if lit {
            Stroke::new(2.0, colors.accent)
        } else if chose {
            Stroke::new(2.0, colors.select)
        } else {
            Stroke::new(1.0, colors.border_strong)
        };
        painter.rect(zone.rect, CornerRadius::same(10), colors.surface, stroke, StrokeKind::Inside);
        let header = zone.rect.top() + HEADER / 2.0;
        painter.text(pos2(zone.rect.left() + INSET, header), Align2::LEFT_CENTER, &zone.card.name, FontId::proportional(15.0), colors.text);
        painter.text(pos2(zone.rect.right() - INSET, header), Align2::RIGHT_CENTER, count, FontId::proportional(13.0), colors.text_muted);
        // In the band of the name, where no agent walks
        if lit {
            painter.text(pos2(zone.rect.center().x, header), Align2::CENTER_CENTER, lang.pick("Déposer ici", "Drop here"), FontId::proportional(15.0), colors.accent);
        }
        if let Some(last) = zone.dots.iter().rfind(|dot| dot.position.is_none()) {
            painter.text(last.centre + vec2(CATCH_RADIUS + 2.0, 0.0), Align2::LEFT_CENTER, lang.pick("sans position", "no position"), FontId::proportional(13.0), colors.text_muted);
        }
    }

    /// An agent: a disk at its place, a button for the keyboard and the screen readers, what the pointer drags. Whether
    /// it was clicked.
    fn dot(&self, ui: &Ui, painter: &Painter, colors: &Colors, zone: &Zone, dot: &Dot) -> bool {
        let lang = self.lang();
        let id = dot_id(&dot.id);
        let response = ui.interact(Rect::from_center_size(dot.centre, egui::Vec2::splat(2.0 * CATCH_RADIUS)), id, Sense::click_and_drag());
        // Its name, its zone, and what the disk shows besides: its state when it is not alive, no place
        let mut said = format!("{}, {}", dot.name, zone.card.name);
        if dot.state != AgentState::Alive {
            said = format!("{said}, {}", dot.state.word(lang));
        }
        if dot.position.is_none() {
            said = format!("{said}, {}", lang.pick("sans position", "no position"));
        }
        response.widget_info(|| WidgetInfo::labeled(WidgetType::Button, true, &said));
        response.dnd_set_drag_payload(Carried { environment: zone.card.id.clone(), agent: dot.id.clone(), name: dot.name.clone() });
        let fill = match dot.state {
            AgentState::Alive => colors.accent,
            AgentState::Transit => colors.st_transit,
            AgentState::Dead => colors.st_dead,
            AgentState::Other(_) => colors.text_muted,
        };
        // Chosen in this zone: an agent on its way to the zone chosen is not ringed where it leaves
        let chosen = self.zone.as_deref() == Some(zone.card.id.as_str()) && self.agent.as_deref() == Some(dot.id.as_str());
        if response.dragged() {
            // Its place stays marked; the disk follows the pointer, over the other zones
            painter.circle_stroke(dot.centre, DOT_RADIUS, Stroke::new(1.5, colors.border_strong));
            if let Some(pointer) = ui.ctx().pointer_interact_pos() {
                let over = ui.ctx().layer_painter(egui::LayerId::new(egui::Order::Tooltip, id));
                over.circle(pointer, DOT_RADIUS + 1.0, fill, Stroke::new(2.0, colors.surface));
                tag(&over, colors, &dot.name, |size| tag_above(pointer, size));
            }
        } else {
            if dot.state == AgentState::Transit {
                // On its way: a ring, not a disk, the colour of the transit being close to the accent (WCAG 1.4.1)
                painter.circle(dot.centre, DOT_RADIUS - 1.0, colors.surface, Stroke::new(2.0, fill));
            } else {
                // A ring of the colour of the zone keeps two disks apart when they overlap
                painter.circle(dot.centre, DOT_RADIUS, fill, Stroke::new(1.5, colors.surface));
            }
            if chosen {
                painter.circle_stroke(dot.centre, DOT_RADIUS + 3.0, Stroke::new(2.0, colors.select));
            }
            if chosen || response.hovered() || response.has_focus() {
                tag(painter, colors, &dot.name, |size| zone.tag_at(dot.centre, size));
            }
        }
        response.clicked()
    }

    /// The panel: the walls of the wanderers, the agent chosen and what can be done with it, its zone, its agents in
    /// buttons, a wanderer to add; then the scenario, below what is played with most.
    fn panel(&mut self, ui: &mut Ui, colors: &Colors) {
        self.walls_part(ui, colors);
        ui.add_space(16.0);
        self.chosen_part(ui, colors);
        ui.add_space(16.0);
        ui.separator();
        ui.add_space(8.0);
        self.zones_part(ui, colors);
        ui.add_space(16.0);
        self.scenario_part(ui, colors);
    }

    /// A zone to create, its name proposed: asked of the first zone of the map that acts, which passes it to the
    /// factory of its program; where none acts, the reason of the first one.
    fn zones_part(&mut self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        if !self.zone_name_written {
            self.zone_name = self.scene.free_zone_name("zone");
        }
        let label = ui.label(lang.pick("Nom de la zone", "Name of the zone"));
        let field = ui.add(text_field(ui, &mut self.zone_name, CONTROL_WIDTH).id_salt("cam-wanderers.zone-name")).labelled_by(label.id);
        if field.changed() {
            self.zone_name_written = true;
            self.zone_name_error = None;
        }
        field_error(ui, colors, self.zone_name_error.as_deref());
        let acts = |zone: &Zone| zone.card.controls(self.busy(&zone.card.id), lang).act;
        let asked = self
            .scene
            .zones
            .iter()
            .find(|zone| acts(zone).is_ok())
            .map(|zone| (zone.card.id.clone(), zone.card.name.clone()))
            .ok_or_else(|| self.scene.zones.first().and_then(|zone| acts(zone).err()).unwrap_or_else(|| lang.pick("Aucune zone lue pour l'instant.", "No zone read yet.").to_string()));
        ui.add_space(4.0);
        if action_button(ui, icons::PLUS, lang.pick("Ajouter une zone", "Add a zone"), asked.is_ok()).clicked()
            && let Ok((environment, asker)) = &asked
        {
            let name = self.zone_name.trim().to_string();
            if name.is_empty() {
                self.zone_name_error = Some(lang.pick("Donne un nom à la zone.", "Give the zone a name.").to_string());
            } else {
                let names = Names { environment: asker.clone(), destination: name.clone(), ..Names::default() };
                self.act(Act { environment: environment.clone(), action: Action::Create { name }, names });
            }
        }
        if let Err(why) = asked {
            ui.label(RichText::new(why).color(colors.text_muted));
        }
    }

    /// The agent chosen and what can be done with it, then its zone; or how to choose one.
    fn chosen_part(&mut self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        let Some(zone) = self.zone.as_ref().and_then(|zone| self.scene.zone(zone)).cloned() else {
            ui.label(RichText::new(lang.pick("Choisis une zone ou un agent sur la carte, ou glisse un agent vers une autre zone.", "Choose a zone or an agent on the map, or drag an agent to another zone.")).color(colors.text_muted));
            return;
        };
        if let Some(dot) = self.agent.as_ref().and_then(|agent| zone.dots.iter().find(|dot| &dot.id == agent)).cloned() {
            self.agent_part(ui, colors, &zone, &dot);
            ui.add_space(16.0);
            ui.separator();
            ui.add_space(8.0);
        }
        self.zone_part(ui, colors, &zone);
    }

    /// The box that opens the walls of the wanderers: ticked when they all say open, half ticked when some do, grey when
    /// none tells its walls or no zone lets the console act. What it does is its description, under the pointer and for the screen readers: a line under
    /// it would push the panel past the window once an agent is chosen; how many are open, or why it is grey, is a line.
    fn walls_part(&mut self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        let (opened, of) = walls_of(&self.walls);
        let shown = match self.walls_asked {
            Some((true, _)) => of,
            Some((false, _)) => 0,
            None => opened,
        };
        let refused = self.dashboard.cards(lang).into_iter().map(|card| card.controls(false, lang).act.err()).reduce(Option::and).flatten();
        let mut ticked = of > 0 && shown == of;
        let mixed = shown > 0 && shown < of;
        let does = lang.pick("Murs levés : un errant qui touche un bord intérieur passe dans la zone voisine.", "Walls open: a wanderer that touches an inner side goes on into the next zone.");
        let response = check_box(ui, egui::Checkbox::new(&mut ticked, lang.pick("Lever les murs", "Open the walls")).indeterminate(mixed), of > 0 && refused.is_none()).on_hover_text(does);
        ui.ctx().accesskit_node_builder(response.id, |node| node.set_description(does));
        // Ticked from half ticked or not: open; unticked: closed
        if response.clicked() {
            self.ask_walls(ticked);
        }
        let said = if of == 0 {
            lang.pick("Aucun agent ne dit ses murs (l'observable walls de l'exemple Wanderers).", "No agent tells its walls (the observable walls of the example Wanderers).").to_string()
        } else if let Some(why) = refused {
            why
        } else if mixed {
            let wanderers = counted(shown, lang, ("errant", "errants"), ("wanderer", "wanderers"));
            lang.pick(&format!("Levés pour {wanderers} sur {of}."), &format!("Open for {wanderers} out of {of}.")).to_string()
        } else {
            return;
        };
        ui.add(egui::Label::new(RichText::new(said).color(colors.text_muted)).wrap());
    }

    /// The scenario: its file, saved or loaded; why it cannot be, in a line under the buttons.
    fn scenario_part(&mut self, ui: &mut Ui, colors: &Colors) {
        let lang = self.lang();
        let label = ui.label(lang.pick("Fichier du scénario", "Scenario file"));
        let field = ui.add(text_field(ui, &mut self.file, CONTROL_WIDTH).id_salt("cam-wanderers.scenario-file")).labelled_by(label.id);
        if field.changed() {
            self.file_error = None;
        }
        field_error(ui, colors, self.file_error.as_deref());
        let zones = self.dashboard.reading().is_some_and(|reading| reading.error.is_none() && !reading.environments.is_empty());
        // A loading acts in every zone: where one cannot, the reason it gives
        let cannot_load = self.dashboard.cards(lang).into_iter().find_map(|card| card.controls(false, lang).act.err());
        let why = match &self.job {
            Some(job) => Some(lang.pick(if job.saves() { "Enregistrement en cours…" } else { "Chargement en cours…" }, if job.saves() { "Saving…" } else { "Loading…" }).to_string()),
            None if !zones => Some(lang.pick("Aucune zone lue pour l'instant.", "No zone read yet.").to_string()),
            None => cannot_load.clone(),
        };
        ui.add_space(4.0);
        let (mut saves, mut loads) = (false, false);
        let free = self.job.is_none() && zones;
        ui.horizontal(|ui| {
            saves = action_button(ui, EXPORT, lang.pick("Enregistrer", "Save"), free).clicked();
            loads = action_button(ui, IMPORT, lang.pick("Charger…", "Load…"), free && cannot_load.is_none()).clicked();
        });
        if let Some(why) = why {
            ui.add(egui::Label::new(RichText::new(why).color(colors.text_muted)).wrap());
        }
        if saves {
            self.save();
        }
        if loads {
            self.load();
        }
    }

    /// The agent chosen: what it is, where it is, where it can go, and its removal.
    fn agent_part(&mut self, ui: &mut Ui, colors: &Colors, zone: &Zone, dot: &Dot) {
        let lang = self.lang();
        ui.heading(&dot.name);
        ui.add_space(4.0);
        let place = |value: Option<f64>| value.map_or_else(|| "·".to_string(), |value| number(value, 2, lang));
        let facts =
            [("Type", dot.type_name.clone().unwrap_or_else(|| "·".into())), ("Zone", zone.card.name.clone()), (lang.pick("État", "State"), dot.state.word(lang)), ("x", place(dot.position.map(|(x, _)| x))), ("y", place(dot.position.map(|(_, y)| y)))];
        egui::Grid::new("cam-wanderers.agent-facts").num_columns(2).spacing([16.0, 6.0]).show(ui, |ui| {
            for (label, value) in facts {
                ui.label(RichText::new(label).color(colors.text_muted));
                ui.label(value);
                ui.end_row();
            }
        });
        ui.add_space(12.0);
        let busy = self.busy(&zone.card.id);
        let act = zone.card.controls(busy, lang).act;
        let destinations = self.dashboard.destinations(&zone.card.id, dot.type_name.as_deref(), lang);
        let label = ui.label(lang.pick("Déplacer vers", "Move to"));
        match &destinations {
            Ok(destinations) => {
                if !destinations.iter().any(|(id, _)| Some(id) == self.destination.as_ref()) {
                    self.destination = destinations.first().map(|(id, _)| id.clone());
                }
                let shown = destinations.iter().find(|(id, _)| Some(id) == self.destination.as_ref()).map_or("·", |(_, name)| name.as_str());
                egui::ComboBox::from_id_salt("cam-wanderers.destination")
                    .selected_text(shown)
                    .width(CONTROL_WIDTH)
                    .show_ui(ui, |ui| {
                        for (id, name) in destinations {
                            ui.selectable_value(&mut self.destination, Some(id.clone()), name);
                        }
                    })
                    .response
                    .labelled_by(label.id);
            }
            Err(why) => {
                ui.label(RichText::new(why).color(colors.text_muted));
            }
        }
        ui.add_space(8.0);
        let carried = Carried { environment: zone.card.id.clone(), agent: dot.id.clone(), name: dot.name.clone() };
        let in_transit = dot.state == AgentState::Transit;
        let (mut moves, mut removes) = (false, false);
        ui.horizontal(|ui| {
            moves = action_button(ui, icons::MOVE, lang.pick("Déplacer", "Move"), act.is_ok() && destinations.is_ok() && !in_transit).clicked();
            removes = action_button(ui, icons::TRASH, lang.pick("Retirer…", "Remove…"), act.is_ok()).clicked();
        });
        // Why the buttons are grey, in words
        let why = match &act {
            Err(why) => Some(why.clone()),
            Ok(()) if in_transit => Some(action::refusal(&json!({"error": "in transit"}), &Aim { agent: &dot.name, ..Aim::default() }, lang)),
            Ok(()) => None,
        };
        if let Some(why) = why {
            ui.label(RichText::new(why).color(colors.text_muted));
        }
        if moves && let Some(to) = self.destination.clone() {
            let dropped = self.scene.dropped(&carried, &to, busy, lang);
            self.drop_agent(dropped);
        }
        if removes {
            let names = Names { environment: zone.card.name.clone(), agent: dot.name.clone(), ..Names::default() };
            self.removal = Some((Act { environment: zone.card.id.clone(), action: Action::Remove { agent: dot.id.clone() }, names }, false));
        }
    }

    /// The zone chosen: its agents in buttons, the same as the dots with larger targets, and a wanderer to add, its name
    /// proposed.
    fn zone_part(&mut self, ui: &mut Ui, colors: &Colors, zone: &Zone) {
        let lang = self.lang();
        ui.heading(&zone.card.name);
        let mut said = counted(zone.card.agents, lang, ("agent", "agents"), ("agent", "agents"));
        if zone.card.paused {
            said = format!("{said}, {}", lang.pick("en pause", "paused"));
        }
        ui.label(RichText::new(said).color(colors.text_muted));
        ui.add_space(8.0);
        for dot in &zone.dots {
            let chosen = self.agent.as_deref() == Some(dot.id.as_str());
            if ui.add(egui::Button::selectable(chosen, dot.name.as_str()).min_size(vec2(CONTROL_WIDTH, 32.0))).clicked() {
                self.choose(zone.card.id.clone(), Some(dot.id.clone()));
            }
        }
        ui.add_space(16.0);
        if !self.name_written {
            self.name = self.scene.free_name("wanderer");
        }
        let label = ui.label(lang.pick("Nom de l'errant", "Name of the wanderer"));
        let field = ui.add(text_field(ui, &mut self.name, CONTROL_WIDTH).id_salt("cam-wanderers.wanderer-name")).labelled_by(label.id);
        if field.changed() {
            self.name_written = true;
            self.name_error = None;
        }
        field_error(ui, colors, self.name_error.as_deref());
        // The zone acts, and accepts the wanderers
        let can_add = zone.card.controls(self.busy(&zone.card.id), lang).act.and_then(|()| {
            if zone.card.types.as_ref().is_some_and(|types| types.iter().any(|accepted| accepted == WANDERER)) {
                Ok(())
            } else {
                Err(action::refusal(&json!({"error": "unknown agent type", "op": "add"}), &Aim { environment: &zone.card.name, agent_type: WANDERER, ..Aim::default() }, lang))
            }
        });
        ui.add_space(4.0);
        if action_button(ui, icons::PLUS, lang.pick("Ajouter un errant", "Add a wanderer"), can_add.is_ok()).clicked() {
            match check_add(WANDERER, &self.name, "", lang) {
                Ok(action) => {
                    let names = Names { environment: zone.card.name.clone(), agent: self.name.trim().to_string(), agent_type: WANDERER.into(), ..Names::default() };
                    self.act(Act { environment: zone.card.id.clone(), action, names });
                }
                Err(errors) => self.name_error = errors.name,
            }
        }
        if let Err(why) = can_add {
            ui.label(RichText::new(why).color(colors.text_muted));
        }
        // The zone stops with its agents, once confirmed; its program decides what comes next
        ui.add_space(8.0);
        let can_stop = zone.card.controls(self.busy(&zone.card.id), lang).act.is_ok();
        if action_button(ui, icons::TRASH, lang.pick("Arrêter la zone…", "Stop the zone…"), can_stop).clicked() {
            let names = Names { environment: zone.card.name.clone(), ..Names::default() };
            self.removal = Some((Act { environment: zone.card.id.clone(), action: Action::Stop, names }, false));
        }
    }

    /// The removal of an agent, or the stop of a zone, to confirm, over the window: as in the console, Cancel first with
    /// the focus.
    fn removal_dialog(&mut self, ctx: &egui::Context, colors: &Colors) {
        let lang = self.lang();
        // The agents of a zone to stop, as the map shows them
        let agents = self.removal.as_ref().and_then(|(act, _)| self.scene.zone(&act.environment)).map_or(0, |zone| zone.card.agents);
        let Some((act, focused)) = self.removal.as_mut() else {
            return;
        };
        let mut close = false;
        let mut send: Option<Act> = None;
        let frame = Frame::new().fill(colors.surface).stroke(Stroke::new(1.0, colors.border)).corner_radius(CornerRadius::same(12)).inner_margin(Margin::same(24));
        let modal = egui::Modal::new(Id::new("cam-wanderers.dialog")).frame(frame).show(ctx, |ui| {
            ui.set_max_width(440.0);
            let (agent, environment) = (act.names.agent.clone(), quoted(&act.names.environment, lang));
            let (heading, said, confirm) = if act.action == Action::Stop {
                let agents = number(agents as f64, 0, lang);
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
                // Cancel first, with the focus: Enter at once does not remove
                let cancel = ui.add(egui::Button::new(lang.pick("Annuler", "Cancel")).min_size(vec2(0.0, 32.0)));
                give_focus(&cancel, focused);
                close |= cancel.clicked();
                let remove = egui::Button::new(RichText::new(confirm).color(colors.on_accent)).fill(colors.critical).min_size(vec2(0.0, 32.0));
                if ui.add(remove).clicked() {
                    send = Some(act.clone());
                    close = true;
                }
            });
        });
        if close || modal.should_close() {
            self.removal = None;
        }
        if let Some(act) = send {
            self.act(act);
        }
    }

    /// The loading to confirm, over the window: as a removal, Cancel first with the focus.
    fn loading_dialog(&mut self, ctx: &egui::Context, colors: &Colors) {
        let lang = self.lang();
        let Some((plan, focused)) = self.loading.as_mut() else {
            return;
        };
        let removed = self.latest.as_ref().map_or(0, |reading| plan.removed(reading));
        let mut close = false;
        let mut confirmed = false;
        let frame = Frame::new().fill(colors.surface).stroke(Stroke::new(1.0, colors.border)).corner_radius(CornerRadius::same(12)).inner_margin(Margin::same(24));
        let modal = egui::Modal::new(Id::new("cam-wanderers.loading")).frame(frame).show(ctx, |ui| {
            ui.set_max_width(440.0);
            let zones = plan.found.len();
            let counted_zones = counted(zones, lang, ("zone", "zones"), ("zone", "zones"));
            ui.heading(lang.pick(&format!("Remplacer les agents de {counted_zones} ?"), &format!("Replace the agents of {counted_zones}?")));
            ui.add_space(8.0);
            let these = lang.agree(zones, ("cette zone", "ces zones"), ("this zone", "these zones"));
            let (removed, added) = (number(removed as f64, 0, lang), number(plan.added() as f64, 0, lang));
            ui.label(lang.pick(
                &format!("Les agents de {these} sont retirés ({removed}), ceux du fichier ajoutés ({added}). Cela ne se défait pas."),
                &format!("The agents of {these} are removed ({removed}), those of the file added ({added}). This cannot be undone."),
            ));
            for missing in plan.missing_said(lang) {
                ui.label(missing);
            }
            ui.add_space(16.0);
            ui.horizontal(|ui| {
                // Cancel first, with the focus: Enter at once does not replace
                let cancel = ui.add(egui::Button::new(lang.pick("Annuler", "Cancel")).min_size(vec2(0.0, 32.0)));
                give_focus(&cancel, focused);
                close |= cancel.clicked();
                let replace = egui::Button::new(RichText::new(lang.pick("Remplacer", "Replace")).color(colors.on_accent)).fill(colors.critical).min_size(vec2(0.0, 32.0));
                if ui.add(replace).clicked() {
                    confirmed = true;
                    close = true;
                }
            });
        });
        let plan = if close || modal.should_close() { self.loading.take().map(|(plan, _)| plan) } else { None };
        if let Some(plan) = plan.filter(|_| confirmed)
            && let Some(reading) = self.latest.as_ref()
        {
            let (job, step) = Job::load(plan, reading, lang);
            self.job = Some(job);
            self.follow(step);
        }
    }

    /// One frame: take the outcomes and the last reading, then draw.
    pub fn draw(&mut self, ui: &mut Ui) {
        let (outcomes, reading) = match &self.source {
            Source::Reader(reader) => (reader.outcomes(), reader.latest()),
            Source::Given(_) => (Vec::new(), None),
        };
        for outcome in outcomes {
            self.take_outcome(outcome);
        }
        // Drawn again when the reader hands a reading over, not on a clock of its own
        if let Some(reading) = reading {
            self.take_reading(reading);
        }
        let wanted = self.settings.theme.preference();
        if ui.ctx().options(|options| options.theme_preference) != wanted {
            ui.ctx().set_theme(wanted);
        }
        let colors = Colors::of_ui(ui);
        egui::Panel::top("cam-wanderers.header").exact_size(56.0).frame(Frame::new().fill(colors.surface).inner_margin(Margin::symmetric(20, 0)).stroke(Stroke::new(1.0, colors.border))).show(ui, |ui| self.header(ui, &colors));
        egui::CentralPanel::default().frame(Frame::new().fill(colors.bg)).show(ui, |ui| {
            // The map, then the panel on its right: drawn in this order, Tab reaches them in the order they are read
            let whole = ui.max_rect();
            let split = whole.right() - PANEL_WIDTH;
            ui.scope_builder(UiBuilder::new().max_rect(Rect::from_min_max(whole.min, pos2(split, whole.bottom()))), |ui| {
                Frame::new().inner_margin(Margin::same(20)).show(ui, |ui| {
                    self.banner(ui, &colors);
                    // The ids of the map do not depend on the banner above it
                    ui.scope_builder(UiBuilder::new().id(Id::new("cam-wanderers.map")), |ui| self.map(ui, &colors));
                });
            });
            ui.scope_builder(UiBuilder::new().max_rect(Rect::from_min_max(pos2(split, whole.top()), whole.max)), |ui| {
                Frame::new().fill(colors.surface).inner_margin(Margin::same(24)).stroke(Stroke::new(1.0, colors.border)).show(ui, |ui| {
                    ui.set_min_size(ui.available_size());
                    egui::ScrollArea::vertical().id_salt("cam-wanderers.panel").show(ui, |ui| self.panel(ui, &colors));
                });
            });
        });
        self.removal_dialog(ui.ctx(), &colors);
        self.loading_dialog(ui.ctx(), &colors);
        style::focus_ring(ui.ctx());
    }
}

impl eframe::App for WanderersApp {
    fn ui(&mut self, ui: &mut egui::Ui, _frame: &mut eframe::Frame) {
        self.draw(ui);
    }
}

/// The id of the disk of an agent, the same from frame to frame.
fn dot_id(agent: &str) -> Id {
    Id::new(("cam-wanderers.agent", agent))
}

/// The name of an agent on a tag of the surface, where `at` puts a tag of its size.
fn tag(painter: &Painter, colors: &Colors, name: &str, at: impl FnOnce(Vec2) -> Rect) {
    let galley = painter.layout_no_wrap(name.to_string(), FontId::proportional(13.0), colors.text);
    let rect = at(galley.size() + vec2(10.0, 4.0));
    painter.rect(rect, CornerRadius::same(4), colors.surface_2, Stroke::new(1.0, colors.border), StrokeKind::Inside);
    painter.galley(rect.min + vec2(5.0, 2.0), galley, colors.text);
}
