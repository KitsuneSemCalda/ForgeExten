-- What a player who rules a village is asked, and what the orders do. Nothing
-- here happens by itself: a council sits only in the village that is played,
-- and everyone else decides as before.

local villages, event = realm.villages, realm.event

-- the council sits four times a year, and once a year on the family
register.component("base:council", {
    now = 0.99, zero = 0, full = 1, rate = 0.0277778, at_once = 1000000,
})
local rewind = behavior.move { value = "council.now", to = "council.zero", speed = "council.at_once" }
local pass = behavior.move { value = "council.now", to = "council.now", speed = "council.rate" }
local waiting = behavior.move { value = "council.now", to = "council.full", speed = "council.rate" }
local ruled = { { value = "seat.ruled", at_least = "seat.one", to = "wait" } }

local function others(v)
    local result = {}
    for _, other in ipairs(villages) do
        if other.name ~= v then
            result[#result + 1] = other.name
        end
    end
    return result
end

-- A council entity that emits `call` every `rate`.
local function council(name, v, call, now, rate)
    local states = {}
    states.off = { when = ruled }
    states.wait = { run = waiting, done = "calling" }
    states.calling = { emit = event(call), run = rewind, done = "wait" }
    register.machine(event(name .. "_machine"), {
        with = { council = "base:council", seat = "base:seat" },
        initial = "off",
        states = states,
    })
    local at = villages[1]
    for _, village in ipairs(villages) do
        if village.name == v then
            at = village
        end
    end
    register.entity(event(name), {
        components = {
            ["base:council"] = { now = now, rate = rate },
            ["base:seat"] = {},
            ["engine:position"] = { x = at.x, z = at.z - 1.5 },
        },
        machine = event(name .. "_machine"),
    })
    realm.councils[#realm.councils + 1] = name
end

-- A council that brings one matter to the chair, and then lets it rest for
-- `days` before bringing it again.
local function matter(name, v, on, told, days)
    register.machine(event(name .. "_machine"), {
        with = { council = "base:council", seat = "base:seat" },
        initial = "off",
        states = {
            off = { when = { { value = "seat.ruled", at_least = "seat.one", to = "ready" } } },
            ready = { on = { [event(on)] = "bringing" } },
            bringing = { emit = event(told), run = pass, done = "settling" },
            settling = { run = rewind, done = "resting" },
            resting = { run = waiting, done = "ready" },
        },
    })
    register.entity(event(name), {
        components = {
            ["base:council"] = { rate = 60 / (days * 24) },
            ["base:seat"] = {},
            ["engine:position"] = { x = 0, z = -1.5 },
        },
        machine = event(name .. "_machine"),
    })
    realm.councils[#realm.councils + 1] = name
end

-- Whether a played village is going hungry: told once when it starts and once
-- when the granary is full again, then repeated quietly every few days for
-- whoever was too ill to hear it.
local function larder(name, v)
    local function spell(states, now, told, again, other_event, other)
        local on = { [event(other_event)] = other }
        states[now] = { emit = event(told), run = rewind, done = now .. "_waiting", on = on }
        states[now .. "_waiting"] = { run = waiting, done = now .. "_again", on = on }
        states[now .. "_again"] = { emit = event(again), run = rewind, done = now .. "_waiting", on = on }
    end
    local states = {
        off = { when = { { value = "seat.ruled", at_least = "seat.one", to = "calm" } } },
        calm = { on = { [event(v .. "_hungry")] = "starving" } },
    }
    spell(states, "starving", v .. "_starving", v .. "_still_starving", v .. "_surplus", "fed")
    spell(states, "fed", v .. "_fed", v .. "_still_fed", v .. "_hungry", "starving")
    register.machine(event(name .. "_machine"), {
        with = { council = "base:council", seat = "base:seat" },
        initial = "off",
        states = states,
    })
    register.entity(event(name), {
        components = {
            ["base:council"] = { rate = 0.5 }, ["base:seat"] = {}, -- five days
            ["engine:position"] = { x = 0, z = -1.5 },
        },
        machine = event(name .. "_machine"),
    })
    realm.councils[#realm.councils + 1] = name
end

-- The hooks the offices call while their states are built.

-- noble: the questions, and what each order sets in motion
function realm.ruler(v, id, states, duties)
    local function ask(name, on, answers)
        local heard = {}
        for answer, target in pairs(answers) do
            heard[event(answer)] = target
        end
        states[name] = { emit = event(on), on = heard }
    end
    local function act(name, emit, run)
        states[name] = { emit = emit, run = run or realm.pass, done = "idle" }
    end
    local spend = behavior.move { value = "purse.money", to = "purse.zero", speed = "purse.spending" }

    local war_and_peace = {}
    for _, w in ipairs(others(v)) do
        war_and_peace[v .. "_order_war_" .. w] = "warring_" .. w
        war_and_peace[v .. "_order_peace_" .. w] = "peacing_" .. w
        act("warring_" .. w, event(v .. "_declares_war_on_" .. w))
        act("peacing_" .. w, event(v .. "_offers_peace_" .. w), spend)
        duties[event(v .. "_wronged_by_" .. w)] = "wronged_" .. w
        ask("wronged_" .. w, v .. "_asks_revenge_" .. w, {
            [v .. "_order_war_" .. w] = "warring_" .. w,
            [v .. "_order_peace_" .. w] = "peacing_" .. w,
            [v .. "_order_nothing"] = "idle",
        })
    end

    local council = {
        [v .. "_order_wall"] = "ordering_wall",
        [v .. "_order_train"] = "ordering_train",
        [v .. "_order_toil"] = "ordering_toil",
        [v .. "_order_tax"] = "taxing",
        [v .. "_order_nothing"] = "idle",
    }
    for answer, target in pairs(war_and_peace) do
        council[answer] = target
    end
    duties[event(v .. "_council_time")] = "council"
    ask("council", v .. "_asks_council", council)
    for _, name in ipairs({ "wall", "train", "toil" }) do
        act("ordering_" .. name, event(v .. "_calls_" .. name))
    end
    -- the levy fills the chair's purse; the village pays it
    act("taxing", event(v .. "_levies"),
        behavior.move { value = "purse.money", to = "purse.max", speed = "purse.spending" })

    duties[event(v .. "_counsel_hunger")] = "counsel"
    states.counsel = {
        when = { { value = "purse.money", at_least = "purse.rich", to = "hunger_rich" } },
        run = realm.pass,
        done = "hunger_poor",
    }
    local poor = { [v .. "_order_tax"] = "taxing", [v .. "_order_nothing"] = "idle" }
    local rich = { [v .. "_order_grain"] = "buying", [v .. "_order_nothing"] = "idle" }
    for _, w in ipairs(others(v)) do
        poor[v .. "_order_war_" .. w] = "warring_" .. w
        rich[v .. "_order_war_" .. w] = "warring_" .. w
    end
    ask("hunger_rich", v .. "_asks_hunger_rich", rich)
    ask("hunger_poor", v .. "_asks_hunger_poor", poor)

    duties[event(v .. "_counsel_surplus")] = "surplus"
    ask("surplus", v .. "_asks_surplus", {
        [v .. "_order_caravan"] = "idle", -- the merchant hears it too
        [v .. "_order_tax"] = "taxing",
        [v .. "_order_nothing"] = "idle",
    })

    ask("infirmary", v .. "_asks_healer", {
        [v .. "_heal_soldier"] = "idle", -- the healer hears these too
        [v .. "_heal_farmer"] = "idle",
        [v .. "_heal_merchant"] = "idle",
        [v .. "_order_nothing"] = "idle",
    })
    duties[event(v .. "_counsel_sick")] = "infirmary"

    duties[event(v .. "_abdicate")] = "retired"
end

-- farmer: a day of extra work fills the granary and leaves them spent
function realm.farmhand(v, states)
    states.toiling = {
        run = behavior.move { value = "needs.hunger", to = "needs.max", speed = "needs.eating" },
        done = "parched",
    }
    states.parched = {
        run = behavior.move { value = "needs.thirst", to = "needs.max", speed = "needs.drinking" },
        done = "reaped",
    }
    states.reaped = { emit = event(v .. "_harvest_in"), run = realm.pass, done = "idle" }
    states.paying = {
        run = behavior.move { value = "purse.money", to = "purse.poor", speed = "needs.eating" },
        done = "idle",
    }
    return { [event(v .. "_calls_toil")] = "toiling", [event(v .. "_taxed")] = "paying" }
end

-- soldier: the wall or the lance
function realm.guard(v, states, duties)
    local function arm(name, attack, guard)
        states[name] = {
            run = behavior.move { value = "power.attack", to = attack, speed = "craft.instant" },
            done = name .. "_too",
        }
        states[name .. "_too"] = {
            run = behavior.move { value = "power.guard", to = guard, speed = "craft.instant" },
            done = "idle",
        }
    end
    arm("walling", "craft.full_attack", "craft.strong_guard")
    arm("drilling", "craft.strong_attack", "craft.full_guard")
    -- the hungry fight worse until the granary is full again
    arm("weakening", "craft.green_attack", "craft.green_guard")
    arm("recovering", "craft.full_attack", "craft.full_guard")
    -- a posture that was ordered holds through hunger, until another is
    states.weakening.when = {
        { value = "power.guard", at_least = "craft.strong_guard", to = "idle" },
        { value = "power.attack", at_least = "craft.strong_attack", to = "idle" },
    }
    -- nothing to recover: already strong, or still a novice
    states.recovering.when = {
        { value = "power.guard", at_least = "craft.full_guard", to = "idle" },
        { value = "craft.proof", at_most = "craft.full", to = "idle" },
    }
    duties[event(v .. "_starving")] = "weakening"
    duties[event(v .. "_fed")] = "recovering"
    duties[event(v .. "_still_starving")] = "weakening"
    duties[event(v .. "_still_fed")] = "recovering"
    duties[event(v .. "_calls_wall")] = "walling"
    duties[event(v .. "_calls_train")] = "drilling"
end

-- healer: sees to everyone as before; an order has one trade seen to first and
-- the others a while later. It never waits to be told.
function realm.physician(v, states, duties)
    for _, trade in ipairs({ "soldier", "farmer", "merchant" }) do
        realm.timed(states, "tending_" .. trade, "first_" .. trade)
        for _, busy in ipairs({ "treating", "treating_waiting" }) do
            states[busy].on = states[busy].on or {}
            states[busy].on[event(v .. "_heal_" .. trade)] = "tending_" .. trade
        end
        states["first_" .. trade] =
            { emit = event(v .. "_cure_" .. trade), run = realm.pass, done = "treating_rest" }
        duties[event(v .. "_heal_" .. trade)] = "tending_" .. trade
    end
    realm.timed(states, "treating_rest", "curing")
end

-- merchant: the caravan of a played village leaves when it is ordered
function realm.trader(v, states, duties)
    states.loading.when = {
        { value = "seat.ruled", at_least = "seat.one", to = "idle" },
    }
    realm.timed(states, "ordered", "departing")
    duties[event(v .. "_order_caravan")] = "ordered"
    states.paying = {
        run = behavior.move { value = "purse.money", to = "purse.poor", speed = "needs.eating" },
        done = "idle",
    }
    duties[event(v .. "_taxed")] = "paying"
end

-- a noble's child, asked once a year how to be brought up: books learn twice
-- as fast, arms fight better and learn half as fast
function realm.pupil(v, id, states, says, free, offices_left, memory)
    local function order(name, run, after)
        states[free .. "_" .. name] = { run = run, done = after or free }
        says[free .. "_" .. name] = "ouve o que se decide"
    end
    local function set(value, to)
        return behavior.move { value = value, to = to, speed = "craft.instant" }
    end
    order("hard", set("craft.pace", "craft.quick"))
    order("arms", set("power.attack", "craft.strong_attack"), free .. "_armed")
    order("armed", set("power.guard", "craft.strong_guard"), free .. "_slowed")
    order("slowed", set("craft.pace", "craft.slow"))
    local heard = {
        [event(id .. "_study_hard")] = free .. "_hard",
        [event(id .. "_study_arms")] = free .. "_arms",
        [event(v .. "_abdicate")] = free,
    }
    for _, office in ipairs(offices_left) do
        heard[event(id .. "_succeeds_" .. office)] = "asking_" .. memory .. "_" .. office
    end
    states[free .. "_asking"] = {
        when = { { value = "seat.ruled", at_least = "seat.one", to = free .. "_asked" } },
        run = realm.pass,
        done = free,
    }
    states[free .. "_asked"] = { emit = event(id .. "_asks_study"), on = heard }
    says[free .. "_asking"], says[free .. "_asked"] = "ouve o que se decide", "ouve o que se decide"
end

-- each village's councils: one for what happens to it, one for its children
for _, village in ipairs(villages) do
    local v = village.name
    council(v .. "_council", v, v .. "_council_time", 0.99, 0.0277778)
    council(v .. "_family_council", v, v .. "_family_time", 0.5, 0.0068493)
    for _, w in ipairs(others(v)) do
        matter(v .. "_grudge_matter_" .. w, v, v .. "_looted_by_" .. w, v .. "_wronged_by_" .. w, 90)
    end
    larder(v .. "_larder", v)
    matter(v .. "_surplus_matter", v, v .. "_surplus", v .. "_counsel_surplus", 120)
    matter(v .. "_hunger_matter", v, v .. "_hungry", v .. "_counsel_hunger", 90)
    matter(v .. "_sick_matter", v, v .. "_someone_sick", v .. "_counsel_sick", 120)
end
