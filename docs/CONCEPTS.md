# The concepts, one by one

What CPPActressMAS adds to ActressMAS in C#, or does in another way. For each one: the problem, what you did in C#, an
example, when to leave it alone, and **who may use it, and how to close it**.

What you know already is in [FROM_CSHARP.md](FROM_CSHARP.md). You need none of this page for a simple simulation.

| To | Read |
|---|---|
| see and share | [Showing and looking](#showing-and-looking) · [Watching](#watching) · [Shared values](#shared-values) · [Spaces](#spaces) · [Order in parallel](#order-in-parallel) |
| talk | [Asking an agent](#asking-an-agent) · [Later](#later) · [Conversations](#conversations) · [What was not delivered](#what-was-not-delivered) |
| run | [In the background, on hold](#in-the-background-on-hold) · [A state kept](#a-state-kept) |
| go outside | [Requests to the environment](#requests-to-the-environment) · [Public and private](#public-and-private) · [Environments that meet](#environments-that-meet) · [Agents that move](#agents-that-move) · [Clients](#clients) · [Adapters](#adapters) · [Administration](#administration) |

## Showing and looking

**The problem.** An agent must know where the others are, without asking each of them.

**In C#**, `Observables["x"] = "3"`, a `PerceptionFilter` and `See`, called before each turn, needed or not.

**Here**, an agent shows a type of yours, and looks when it needs to:

``` cpp
struct Light {
	bool m_on = false;
};
struct Lamp : cam::Agent {
	void setup() override { show(Light{true}); }
	void default_action() override {
		for (const auto& seen: look<Light>()) {
			cam::print(seen.m_name, seen.m_view.m_on ? " is on" : " is off");
		}
	}
};
```

**Not for an event.** Shown twice in a turn, only the last one is seen in parallel. What must not be missed is a message.

**Who sees it.** The agents of the same environment. If the type has a `to_json()`, the administration channel shows it
too: [close it there](#administration), or give it no `to_json()`.

Example: [19-rumour](../Examples/19-rumour/README.md).

## Watching

**The problem.** Most of the time nothing changed, and an agent that looks at all the others at each turn reads the same
things again, and must remember what it has seen.

**In C#**, `See` is called before each turn with all that the filter lets through, changed or not. Nothing says what changed.

**Here**, an agent says once what it follows, and is called for the changes only:

``` cpp
struct Light {
	bool m_on = false;
};
struct Ship : cam::Agent {
	void setup() override {
		watch<Light>([this](const cam::Change<Light>& light) {
			if (light.m_view) {
				cam::print(light.m_name, light.m_view->m_on ? " is on" : " is off");
			} else {
				cam::print(light.m_name, " is gone");  // stopped, removed, or in another environment
				unwatch<Light>();
			}
		});
	}
};
```

**When it is called.** At the start of a turn of the agent that watches, before its messages and its action.

| | It hears |
|---|---|
| the first time | of all that is shown already |
| then, in `Parallel` | in the next turn, as a look would see it |
| then, one agent after the other | at its next turn, in the same turn or in the next one |
| two `show` before its turn | of the last one only: a view is a state, not an event |
| a `show` of the same value | of it too: the types are not compared |
| what it shows itself | nothing |

`watch<Light>(id, then)` follows one agent, even one that is not there yet.

**When to prefer `look`.** To count, compare or draw all the others at each turn, whether they changed or not, as the
cells of the [game of life](../Examples/13-game-of-life/README.md). For the agents around in a space, too: `watch` knows no
distance. When few views change, `watch` spares most of the work; when all of them do, both cost about the same.

**Who can watch.** Only an agent, and only what `look` would show it, in its own environment. A client, an adapter or
another environment cannot. The function runs in the turn of the agent that watches, never in the thread of another one,
and nothing is kept of the changes while nobody watches.

**An agent that moves** leaves its watches behind. Its `setup()`, which runs again there, begins new ones.

Example: [05-observables](../Examples/05-observables/README.md).

## Shared values

**The problem.** Every agent reads the same price, the same map, the same clock.

**In C#**, `Environment.Memory["price"]`: any type under a text, a cast at each reading, and nothing against two agents
that write at the same time.

**Here**, one value of each type. A change is a function, so that none is lost, even when all the agents change it at once:

``` cpp
struct Board {
	int m_price = 8;
	int m_buyers = 0;
};
environment.share(Board{});                                    // once, before start()
struct Buyer : cam::Agent {
	void default_action() override {
		if (shared<Board>().m_price < 10) {
			change<Board>([](Board& board) { board.m_buyers++; });
		}
	}
};
```

**Not for what one agent says of itself**: that is `show`. Not to talk to one agent: that is a message.

**Who reads it.** The agents of the environment and its program. Nothing outside does.

Example: [20-market](../Examples/20-market/README.md).

## Spaces

**The problem.** Finding the agents around a place, among thousands, without reading them all.

**In C#**, the positions are observables, and each agent compares itself with all the others.

**Here**, a grid, a plane, or a space of yours keeps them by place: `look(1)` gives the neighbours. [SPACES.md](SPACES.md)
has the examples.

**Not for agents tied by relations** rather than distance: they keep the ids of their friends
([19-rumour](../Examples/19-rumour/README.md)).

**Who sees it.** As [what an agent shows](#showing-and-looking); the place comes with it.

## Order in parallel

**The problem.** With several threads, what an agent sees should not depend on which thread was the fastest.

**In C#**, an agent of a parallel turn sees the others as they are at that instant: two runs may differ.

**Here**, every agent of a parallel turn sees the others, the shared values and the spaces **as they were when the turn
began**. In sequence, it sees each change at once, as in C#.

``` cpp
cam::Environment l_exact({.m_mode = cam::Mode::Sequential, .m_seed = 1});  // the same run each time
cam::Environment l_fast({.m_mode = cam::Mode::Parallel});                 // every core of the machine
```

**Not both at once**: draws are repeated by a seed in the sequential modes only.

## Asking an agent

**The problem.** Ask ten sellers for their price, and go on once all have answered, or after five turns if one is silent.

**In C#**, you count the answers yourself, in `Act`, and recognize them among the other messages.

**Here**, the answers come together, and never through `action`:

``` cpp
struct Buyer : cam::Agent {
	void setup() override {
		ask(agents_by_fragment("seller-"), "price?", 5, [this](const Replies& replies) {
			cam::print(replies.size(), " answers");             // at most five turns later
			stop();
		});
	}
};
struct Seller : cam::Agent {
	void action(const cam::MessagePointer& message) override { send(message->sender(), 12); }  // as to any message
};
```

The agent is not held back meanwhile: it runs its turns and reads its messages.

**Not for a conversation in several steps**: the address that asks serves for one question.

**Who may use it.** Agents, among themselves, in one environment or several. A program outside has
[its own way in](#requests-to-the-environment).

Example: [12-contract-net](../Examples/12-contract-net/README.md).

## Later

**The problem.** Do something in three turns.

**In C#**, a counter, decremented in `ActDefault`.

**Here**, `after`:

``` cpp
struct Kettle : cam::Agent {
	void setup() override {
		after(3, [this] { cam::print(name(), ": it boils, turn ", turn()); });
	}
};
```

The turn where it runs is not an idle one: `default_action` is not called at that turn. **Not for a clock**: it counts
turns, not seconds. It does not travel with an agent that moves.

Example: [19-rumour](../Examples/19-rumour/README.md).

## Conversations

**The problem.** Two orders with the same courier: which one is this answer about?

**In C#**, `message.ConversationId`, rarely used by its examples.

**Here**, the same, as an option of every send. It crosses the network, and reaches an agent in C#:

``` cpp
struct Courier : cam::Agent {
	void action(const cam::MessagePointer& message) override {
		send(message->sender(), "delivered", {.m_conversation_id = message->conversation_id()});
	}
};
```

**Not to wait for answers**: `ask` does that. The id is a label that the sender chose: it proves nothing about who wrote.

Example: [21-dispatch](../Examples/21-dispatch/README.md).

## What was not delivered

**The problem.** A message to an agent that left, to a program that stopped.

**In C#**, it vanishes.

**Here**, it still does by default: a simulation does not stop for that. But a send gives a `Result`, which says what is
known at once, and the environment is told of what fails later:

``` cpp
struct Watched : cam::Environment {
	void on_delivery_failure(const cam::Error& error) override { cam::print("lost: ", error.m_message); }
};
if (const auto l_sent = l_environment.send(id, id, "hello"); !l_sent) {
	cam::print("not sent: ", l_sent.error().m_message);
}
```

`statistics()` counts the rest. **A success is not a receipt**: the message left, nobody says it was read. When it
matters, `ask`, and see who answered.

## In the background, on hold

**The problem.** A window to draw, a server to feed, while the simulation runs. Or a turn to look at closely.

**In C#**, `Start()` holds the program until the end; the rest is a thread of yours.

**Here**, the simulation runs beside the program, and holds when told to:

``` cpp
const cam::Run l_run = l_environment.start_in_background();
l_environment.pause();
l_environment.step(3);  // three turns, then on hold again
l_environment.resume();
```

The `Run` stops the simulation when it goes away: declare it after its environment. **From the program, read the agents
through `look`, `picture()` of a space, or [a request](#requests-to-the-environment)**, never through a pointer kept to
an agent: another thread is running it.

**Who may use it.** The program. A tool too, through [the administration](#administration), if it may act.

Example: [13-game-of-life](../Examples/13-game-of-life/README.md).

## A state kept

**The problem.** Stop today, go on tomorrow; or send an agent elsewhere.

**In C#**, `SaveState` and `LoadState`, with a class of state for each type of agent, written in a binary format.

**Here**, the same two functions, in JSON:

``` cpp
struct Counter : cam::Agent {
	using Agent::Agent;
	int m_count = 0;
	cam::json save_state() const override { return {{"count", m_count}}; }
	void load_state(const cam::json& state) override { m_count = state.at("count").get<int>(); }
};
```

What waits is not in it: the questions asked and the `after` to come are yours to start again, in `setup()`.

**Who reads it.** The program, the environments where the agent goes, and **the administration channel, for whoever may
read**: write no password in a state. What comes back from a network or a file is checked by your `load_state`.

Example: [07-save-restore](../Examples/07-save-restore/README.md).

## Requests to the environment

**The problem.** An operator asks the temperature of a building. The building is made of agents, but that is its own
business: tomorrow there will be more of them, or others.

**In C#**, nothing: another program joins with agents, and must know the names of yours.

**Here, the outside asks the environment, not its agents.** The environment declares what it answers, itself or through an
agent that stays hidden:

``` cpp
l_environment.answer("temperature", [&](const cam::Message&) {  // between two turns, while no agent runs
	return cam::json{{"agents", l_environment.agents_count()}};
});
l_environment.answer_by("open-valve", "valve");                 // the agent "valve" answers, in its own time

const cam::Client l_operator({.m_protocol = cam::Protocol::Loopback});
const auto l_answer = l_operator.ask("building", "temperature", {}, std::chrono::seconds(2)).get();
```

`answer` for what is read at once, an average for example. `answer_by` for what takes turns.

**Not between agents**: they write to each other. **Never wait for the future inside an agent**: it holds the simulation.

**Who may ask.** Everyone who joins the namespace, and every adapter with a route to it. What is not declared is refused,
and so is a message sent straight to a private agent. A request that acts on something deserves a check of its content; to
let in only those you know, use [certificates](CERTIFICATES.md).

Example: [06-ask](../Examples/06-ask/README.md).

## Public and private

**The problem.** Which agents may the outside see? An environment is like an object: its requests are its public functions,
its agents are its private members.

**In C#**, all are public: who connects reaches every agent it can name.

**Here, an agent is private until its environment opens it**, one by one, never by itself:

``` cpp
struct Station : cam::Agent {
	explicit Station(const std::string& name) : Agent(name) {}
};
const cam::AgentId l_station = l_environment.add<Station>("station 07");
const bool l_open = static_cast<bool>(l_environment.make_public(l_station));  // this one alone; make_private() closes it
```

| The environment writes | The outside may | Who signs the answer |
|---|---|---|
| nothing | nothing: refused, and counted | nobody |
| `answer`, `answer_by` | make that request | the environment: the agent stays hidden |
| `make_public(id)` | ask this agent by its name, write to its id | the agent |

**The outside** is a client with its adapters, a bus behind its routes, and whoever calls `ask`. **Inside**, `send` reaches
any agent by its id: the program that holds the environment, an adapter you attach to it, the agents of linked
environments.

- A declared request comes before a public agent of the same name.
- An agent that moves is private where it arrives: that environment decides.
- An agent that writes to an adapter gives it its id, and may get an answer.
- A public agent receives anything from anyone who joins: it checks what it reads.
- Private is closed, not secret: [SECURITY.md](../SECURITY.md#known-limits) says what the network still shows.

Prefer a request: you may change the agents behind it. Open an agent when the outside must tell it from the others, such
as a station among a thousand.

Example: [06-ask](../Examples/06-ask/README.md).

## Environments that meet

**The problem.** A system in several parts, in one program, on one machine or on several.

**In C#**, one environment per program, in a container, and a server between them.

**Here**, there is no container and no server to write. An environment is both, and names itself:

``` cpp
cam::Environment l_north({.m_endpoint = {.m_name = "north"}});
cam::Environment l_south({.m_endpoint = {.m_name = "south"}});  // same program: they see each other
```

One setting opens the machine, or a network: [NETWORK.md](NETWORK.md). A namespace keeps two systems apart.

By id, a message finds its agent anywhere. By name, it stays in its environment unless you ask for the network: a second
`supervisor` elsewhere does not take your messages by surprise.

**Who gets in.** Nobody by default. Once a network is open: anyone who knows the address, as **a namespace is not a
password**. [Certificates](CERTIFICATES.md) close it.

Example: [09-network](../Examples/09-network/README.md).

## Agents that move

**The problem.** An agent that visits several machines, or a load to spread.

**In C#**, `Move(container)`: the agent leaves, and is lost if the container does not take it.

**Here**, `move(environment_id)`. The origin keeps the agent aside until the destination has started it. Refused, it goes
on where it was, and `move_failed` says why.

``` cpp
struct Visitor : cam::Agent {
	void default_action() override {
		if (const auto l_south = find_environment("south"); l_south && can_move(*l_south)) {
			move(*l_south);
		}
	}
	void move_failed(const cam::Error& error) override { cam::print("still here: ", error.m_message); }
};
```

**Who may send you agents.** An agent that arrives runs your code, with a state you did not write. From the same machine,
every type of the program is accepted. **From a network, none**, until you name it:

``` cpp
struct Sensor : cam::Agent {
	using Agent::Agent;
};
l_environment.register_agent_type<Sensor>("Sensor");  // this type may arrive here
```

`m_accepted_agent_types` is a stricter list, for the machine too; an empty list accepts nobody.

Example: [08-migration](../Examples/08-migration/README.md).

## Clients

**The problem.** A tool that asks and leaves, without agents or turns.

**In C#**, a container with an agent made for that.

**Here**, a `cam::Client`: it joins the namespace, [asks](#requests-to-the-environment), and shows in no list of
environments.

**Who may use it.** As anyone who joins: what the environments declared, and what [the administration](#administration)
gives.

Example: [10-admin](../Examples/10-admin/README.md).

## Adapters

**The problem.** Sensors on MQTT, a web page: programs that know nothing of agents.

**In C#**, a thread of yours, and messages pushed into the environment.

**Here**, an adapter turns the topics or the paths of a bus into requests. For the agents, it is one more name to write to.
[ADAPTERS.md](ADAPTERS.md) has the REST and MQTT ones, and how to write yours.

**Not between your own programs**: environments talk to each other better, and an agent can move.

**Who gets in.** Whoever the bus lets in: a token or a certificate for REST, the accounts of the broker for MQTT. The
REST adapter listens to this machine only, until you say otherwise.

Example: [11-adapter](../Examples/11-adapter/README.md).

## Administration

**The problem.** What is this system doing? Hold it, look at one agent, remove it.

**In C#**, the debugger, or prints.

**Here**, every environment answers a channel of its own, that [the tools](../tools/README.md) speak: `cam`, a command
line, and a console with windows. Nothing to write in your program.

**Who may use it**, by default:

| From | May |
|---|---|
| your user, on this machine | read and act |
| a network | **read**: names, what the agents show with a `to_json()`, their saved states |
| an adapter | read, if a route leads to it |

``` cpp
cam::Environment l_closed({.m_admin = false});                                                   // for nobody
cam::Environment l_private({.m_admin_rights = {.m_network = cam::AdminRole::None}});  // from this machine only
```

More: [ADMIN.md](ADMIN.md).
