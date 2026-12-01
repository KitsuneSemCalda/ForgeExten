-- A few villages and what happens between them. Each rule is small:
--   a granary fills while the village farms and empties while it feasts;
--   a hungry village marches on a neighbour it has no truce with;
--   an army on the road leaves its walls empty;
--   a repelled raid ends in a truce, a successful one in a grudge.
-- The scene sends no event: the history comes out of these.
-- The people who carry these out are in npcs.lua.

-- Time: one tick is one hour of this world. The engine runs 60 ticks a second
-- and move speeds are per second, so a speed of 60 / n of the way takes n hours.
register.calendar("base:years", {
    ticks_per_day = 24,
    days_per_year = 365,
    text = "ano {year}, dia {day}, {hour}h",
})

-- A raid is won by numbers that travel with the events: the attack of the
-- soldier who leads it against the guard of whoever holds the walls.
-- Each village differs only in how fast it farms and eats.
-- x and z say where it stands on the map, in meters.
local villages = {
    { name = "red", title = "Vila Rubra", farm = 0.17, eat = 0.23, x = -7, z = 4 },
    { name = "green", title = "Vila Verde", farm = 0.31, eat = 0.13, x = 7, z = 4 },
    { name = "blue", title = "Vila Azul", farm = 0.23, eat = 0.25, x = 0, z = -7 },
}

register.component("base:store", { food = 0, empty = 0, full = 1, farm = 0.2, eat = 0.2, spoil = 2, at_once = 1000000 })
register.component("base:clock", { now = 0, zero = 0, full = 1, rate = 1, at_once = 1000000 })
register.component("base:road", { done = 0, there = 1, back = 0, pace = 0.3 })

-- the attack of the army on the road
register.component("base:host", { attack = 0 })
-- the blow that reaches the walls, against who holds them
register.component("base:walls", { foe = 0, guard = 14, militia = 14 })
-- what a noble's charm has to reach for the other side to talk
register.component("base:pact", {
    charm = 0, persuasive = 8,
    -- which side a player rules, whose grudges then wait for an order
    red_ruled = 0, green_ruled = 0, blue_ruled = 0, one = 1,
})

local store = { store = "base:store" }
local clock = { clock = "base:clock" }

local function event(name)
    return "base:" .. name
end

-- the engine's position component
local function at(x, z)
    return { x = x, z = z }
end

local rewind = behavior.move { value = "clock.now", to = "clock.zero", speed = "clock.at_once" }
local wait = behavior.move { value = "clock.now", to = "clock.full", speed = "clock.rate" }
-- already there, so the state is left on the next tick
local pass = behavior.move { value = "clock.now", to = "clock.now", speed = "clock.rate" }

-- Adds to `states` a state that lasts one clock and then goes to `after`. It
-- is entered through `name`, which winds the clock back.
local function timed(states, name, after, emit, on)
    local function heard()
        local copy = {}
        for event_name, target in pairs(on or {}) do
            copy[event_name] = target
        end
        return on and copy
    end
    states[name] = { emit = emit, on = heard(), run = rewind, done = name .. "_waiting" }
    states[name .. "_waiting"] = { on = heard(), run = wait, done = after }
end

local function others(village)
    local result = {}
    for _, other in ipairs(villages) do
        if other.name ~= village.name then
            result[#result + 1] = other.name
        end
    end
    return result
end

local function title(name)
    for _, village in ipairs(villages) do
        if village.name == name then
            return village.title
        end
    end
end

local function rule(name, on, send, to)
    register.rule(event(name), { on = event(on), send = event(send), to = event(to) })
end

for _, village in ipairs(villages) do
    local v = village.name

    -- economy: the fields only yield while someone tends them
    local idle, tended = event(v .. "_fields_idle"), event(v .. "_fields_tended")
    local loot, looted = event(v .. "_gets_loot"), event(v .. "_is_looted")
    local farm = behavior.move { value = "store.food", to = "store.full", speed = "store.farm" }
    local eat = behavior.move { value = "store.food", to = "store.empty", speed = "store.eat" }
    local burn = behavior.move { value = "store.food", to = "store.empty", speed = "store.spoil" }
    -- what a caravan or a sacking brings fills the store before it is told
    local fill = behavior.move { value = "store.food", to = "store.full", speed = "store.at_once" }
    local lean = { [loot] = "filling", [idle] = "stalled" }
    local full = { [looted] = "burning", [idle] = "rich_untended" }
    local bare = { [loot] = "filling_untended", [tended] = "farming" }
    local spare = { [looted] = "burning_untended", [tended] = "rich_again" }
    register.machine(event(v .. "_economy"), {
        with = store,
        initial = "farming",
        states = {
            farming = { run = farm, done = "rich", on = lean },
            filling = { run = fill, done = "rich",
                on = { [looted] = "burning", [idle] = "filling_untended" } },
            filling_untended = { run = fill, done = "gift_untended",
                on = { [looted] = "burning_untended", [tended] = "filling" } },
            rich = { emit = event(v .. "_surplus"), run = eat, done = "hungry", on = full },
            rich_again = { run = eat, done = "hungry", on = full },
            hungry = { emit = event(v .. "_hungry"), run = farm, done = "rich", on = lean },
            burning = { run = burn, done = "hungry", on = { [idle] = "burning_untended" } },
            stalled = { on = bare },
            famine = { emit = event(v .. "_hungry"), on = bare },
            rich_untended = { run = eat, done = "famine", on = spare },
            gift_untended = { emit = event(v .. "_surplus"), run = eat, done = "famine", on = spare },
            burning_untended = { run = burn, done = "famine", on = { [tended] = "burning" } },
        },
    })

    -- one troop for each neighbour, each with one march at a time
    for _, w in ipairs(others(village)) do
        local troop = v .. "_army_" .. w
        local orders = { [event(v .. "_march_on_" .. w)] = { to = "marching", store = "host.attack" } }
        register.machine(event(troop), {
            with = { road = "base:road", host = "base:host" },
            initial = "home",
            states = {
                home = { on = orders },
                marching = {
                    emit = event(troop .. "_left"),
                    run = behavior.move { value = "road.done", to = "road.there", speed = "road.pace" },
                    done = "striking",
                },
                striking = {
                    emit = { name = event(v .. "_attacks_" .. w), carry = "host.attack" },
                    run = behavior.move { value = "road.done", to = "road.back", speed = "road.pace" },
                    done = "returned",
                },
                returned = { emit = event(troop .. "_home"), on = orders },
            },
        })
    end

    -- walls: the soldier holds them with both troops home; a troop on the road
    -- leaves them to the militia. The state says which troops are away.
    local first, second = others(village)[1], others(village)[2]
    local held_names = { "guarded", "away_" .. first, "away_" .. second, "unguarded" }
    -- what each state becomes when a troop leaves or comes back
    local after = {
        guarded = { [first .. "_left"] = "away_" .. first, [second .. "_left"] = "away_" .. second },
        ["away_" .. first] = { [first .. "_home"] = "guarded", [second .. "_left"] = "unguarded" },
        ["away_" .. second] = { [second .. "_home"] = "guarded", [first .. "_left"] = "unguarded" },
        unguarded = { [first .. "_home"] = "away_" .. second, [second .. "_home"] = "away_" .. first },
    }
    local suffix = {
        guarded = "", ["away_" .. first] = "_out_" .. first,
        ["away_" .. second] = "_out_" .. second, unguarded = "_away",
    }
    local walls = {}
    -- news of the troops, heard in a held state or in the middle of a blow
    local function news(held, target)
        local on = {}
        for change, next_held in pairs(after[held]) do
            on[event(v .. "_army_" .. change)] = target(next_held)
        end
        return on
    end
    for _, held in ipairs(held_names) do
        walls[held] = { on = news(held, function(next_held) return next_held end) }
        for _, name in ipairs({ "_guard_up", "_guard_down" }) do
            walls[held].on[event(v .. name)] = { to = held, store = "walls.guard" }
        end
        local by = held == "guarded" and "walls.guard" or "walls.militia"
        for _, w in ipairs(others(village)) do
            local id = w .. suffix[held]
            local loot = { name = event(w .. "_loots_" .. v), carry = "walls.foe" }
            walls[held].on[event(w .. "_attacks_" .. v)] = { to = "struck_by_" .. id, store = "walls.foe" }
            walls["struck_by_" .. id] = {
                when = { { value = "walls.foe", at_least = by, to = "falling_to_" .. id } },
                run = pass,
                done = "repelling_" .. id,
                on = news(held, function(next_held) return "struck_by_" .. w .. suffix[next_held] end),
            }
            -- what these two had to say was said on entry
            local moved_on = news(held, function(next_held) return next_held end)
            walls["repelling_" .. id] = {
                emit = event(v .. "_repels_" .. w), run = pass, done = held, on = moved_on,
            }
            walls["falling_to_" .. id] = { emit = loot, run = pass, done = held, on = moved_on }
        end
    end
    register.machine(event(v .. "_walls"), {
        with = { clock = "base:clock", walls = "base:walls" }, initial = "guarded", states = walls,
    })

    register.entity(event(v .. "_granary"), {
        components = {
            ["base:store"] = { farm = village.farm, eat = village.eat },
            ["engine:position"] = at(village.x, village.z),
        },
        machine = event(v .. "_economy"),
        look = event("granary_" .. v),
    })
    for k, w in ipairs(others(village)) do
        register.entity(event(v .. "_soldiers_" .. w), {
            components = {
                ["base:road"] = {}, ["base:host"] = {},
                ["engine:position"] = at(village.x + 2.4, village.z + (k - 1.5) * 1.2),
            },
            machine = event(v .. "_army_" .. w),
            look = event("soldiers_" .. v),
        })
    end
    register.entity(event(v .. "_gate"), {
        components = {
            ["base:clock"] = {}, ["base:walls"] = {},
            ["engine:position"] = at(village.x, village.z + 2.2),
        },
        machine = event(v .. "_walls"),
        look = event("gate_" .. v),
    })
end

-- diplomacy: one entity for each pair of villages remembers how they stand
local pairs_of_villages = {}
for i = 1, #villages do
    for j = i + 1, #villages do
        pairs_of_villages[#pairs_of_villages + 1] = { villages[i].name, villages[j].name }
    end
end

for _, pair in ipairs(pairs_of_villages) do
    local a, b = pair[1], pair[2]
    local id = a .. "_" .. b
    local states = { neutral = { on = {} }, wary = { on = {} } }
    for _, side in ipairs({ { a, b }, { b, a } }) do
        local from, to = side[1], side[2]
        -- a charming noble talks the other side round, but only once
        local war = event(from .. "_declares_war")
        states.neutral.on[war] = { to = from .. "_heard", store = "pact.charm" }
        states.wary.on[war] = from .. "_raids"
        states[from .. "_heard"] = {
            when = { { value = "pact.charm", at_least = "pact.persuasive", to = from .. "_charms" } },
            run = pass,
            done = from .. "_raids",
        }
        states[from .. "_charms"] = {
            emit = event(from .. "_charms_" .. to), run = pass, done = "wary",
        }
        -- a raid that never arrives (the army was busy) is forgotten
        timed(states, from .. "_raids", "neutral", event(from .. "_march_on_" .. to), {
            [event(to .. "_repels_" .. from)] = "truce",
            [event(from .. "_loots_" .. to)] = to .. "_grudge",
        })
        -- the robbed side answers as soon as it can use the loot back
        timed(states, from .. "_grudge", "neutral", event(from .. "_swears_revenge_on_" .. to), {
            [event(from .. "_surplus")] = from .. "_raids",
            [event(from .. "_hungry")] = from .. "_raids",
        })
    end
    timed(states, "truce", "neutral", event(id .. "_truce"))
    for _, side in ipairs({ { a, b }, { b, a } }) do
        local from, to = side[1], side[2]
        timed(states, from .. "_resenting", "neutral")
        states[from .. "_grudge"].when =
            { { value = "pact." .. from .. "_ruled", at_least = "pact.one",
                to = from .. "_resenting" } }
    end
    -- what a player orders is done whatever the two were up to
    for state_name, state in pairs(states) do
        for _, side in ipairs({ { a, b }, { b, a } }) do
            local from, to = side[1], side[2]
            state.on = state.on or {}
            if not state_name:match("^" .. from .. "_raids") then
                state.on[event(from .. "_declares_war_on_" .. to)] = from .. "_raids"
            end
            if not state_name:match("^truce") then
                state.on[event(from .. "_offers_peace_" .. to)] = "truce"
            end
        end
    end
    register.machine(event(id .. "_relation"), {
        with = { clock = "base:clock", pact = "base:pact" }, initial = "neutral", states = states,
    })
    -- the envoys stand halfway between the two villages
    local first, second
    for _, village in ipairs(villages) do
        if village.name == a then first = village end
        if village.name == b then second = village end
    end
    register.entity(event(id .. "_envoys"), {
        components = {
            ["base:clock"] = { rate = 0.12 },
            ["base:pact"] = {},
            ["engine:position"] = at((first.x + second.x) / 2, (first.z + second.z) / 2),
        },
        machine = event(id .. "_relation"),
        look = "base:envoys",
    })
end

-- the world: who hears what
for _, village in ipairs(villages) do
    local v = village.name
    for _, w in ipairs(others(village)) do
        for _, change in ipairs({ "_left", "_home" }) do
            local news = v .. "_army_" .. w .. change
            rule(news .. "_at_the_walls", news, news, v .. "_gate")
        end
        local attack = v .. "_attacks_" .. w
        rule(attack .. "_at_the_gate", attack, attack, w .. "_gate")
        rule(v .. "_loot_from_" .. w, v .. "_loots_" .. w, v .. "_gets_loot", v .. "_granary")
        rule(w .. "_loses_to_" .. v, v .. "_loots_" .. w, w .. "_is_looted", w .. "_granary")
    end
end

for _, pair in ipairs(pairs_of_villages) do
    local envoys = pair[1] .. "_" .. pair[2] .. "_envoys"
    for _, side in ipairs({ { pair[1], pair[2] }, { pair[2], pair[1] } }) do
        local from, to = side[1], side[2]
        local id = from .. "_" .. to
        rule(id .. "_news_hunger", from .. "_hungry", from .. "_hungry", envoys)
        rule(id .. "_news_surplus", from .. "_surplus", from .. "_surplus", envoys)
        rule(id .. "_news_war", from .. "_declares_war", from .. "_declares_war", envoys)
        rule(id .. "_news_repelled", to .. "_repels_" .. from, to .. "_repels_" .. from, envoys)
        rule(id .. "_news_looted", from .. "_loots_" .. to, from .. "_loots_" .. to, envoys)
    end
end

register.machine("base:years", {
    with = clock,
    initial = "autumn",
    states = {
        autumn = { run = wait, done = "ending" },
        ending = { emit = "base:first_snow", run = rewind, done = "autumn" },
    },
})
-- the sun marks the hours that people live by, a week at a time, and on the
-- seventh day calls them to the fair instead of to work. A mark takes an hour;
-- what is left until the next one is waited with the rate for that many hours,
-- a little fast so that rounding never adds an hour.
register.component("base:day", {
    now = 0, zero = 0, full = 1, at_once = 1000000,
    one = 120, four = 17.1, five = 13.3, six = 10.9,
})
local rewind_day = behavior.move { value = "day.now", to = "day.zero", speed = "day.at_once" }
local function waiting(rate)
    return behavior.move { value = "day.now", to = "day.full", speed = "day." .. rate }
end
local next_tick = behavior.move { value = "day.now", to = "day.now", speed = "day.one" }
local waits = { [1] = "one", [4] = "four", [5] = "five", [6] = "six" }
local hours = {
    { 4, "first_light" }, { 6, "dawn" }, { 7, "work_time" }, { 12, "noon" },
    { 13, "afternoon" }, { 18, "dusk" }, { 20, "evening" }, { 22, "bedtime" },
}
local light = {
    first_light = "É madrugada.", dawn = "O sol está no céu.",
    work_time = "O sol está no céu.", noon = "O sol está no céu.",
    afternoon = "O sol está no céu.", dusk = "É noite.", evening = "É noite.",
    bedtime = "É noite.",
}
local week = 7
local sun = { before = { run = waiting("five"), done = "day1_first_light" } }
local sky = { before = "É madrugada." }
for day = 1, week do
    for i, mark in ipairs(hours) do
        local hour, name = mark[1], mark[2]
        local following = hours[i % #hours + 1]
        local gap = (following[1] - hour) % 24
        local state = "day" .. day .. "_" .. name
        local after = "day" .. (i < #hours and day or day % week + 1) .. "_" .. following[2]
        local fair = day == week and (name == "work_time" or name == "afternoon")
        local emit = event(fair and "fair_time" or name)
        if gap == 1 then
            sun[state] = { emit = emit, run = next_tick, done = after }
        else
            sun[state] = { emit = emit, run = rewind_day, done = state .. "_wait" }
            sun[state .. "_wait"] = { run = waiting(waits[gap - 1]), done = after }
        end
        local text = light[name]
        if day == week and text == "O sol está no céu." then
            text = "É dia de feira."
        end
        sky[state] = text
        if gap > 1 then
            sky[state .. "_wait"] = text
        end
    end
end
register.machine("base:daylight", { with = { day = "base:day" }, initial = "before", states = sun })
register.entity("base:sun", {
    components = { ["base:day"] = {}, ["engine:position"] = at(0, -1.5) },
    machine = "base:daylight",
})

register.entity("base:almanac", {
    components = { ["base:clock"] = { rate = 0.04 }, ["engine:position"] = at(0, 0) },
    machine = "base:years",
})

-- what npcs.lua needs from here; it adds to `people`
realm = {
    villages = villages, event = event, rule = rule, timed = timed, title = title,
    rewind = rewind, wait = wait, pass = pass, people = {}, councils = {},
}
-- ruled is 1 for whoever a player rules
register.component("base:seat", { ruled = 0, one = 1 })
include("player.lua")

local entities = {}
local function place(name)
    entities[#entities + 1] = { name = name, type = event(name) }
end
for _, village in ipairs(villages) do
    place(village.name .. "_granary")
    for _, w in ipairs(others(village)) do
        place(village.name .. "_soldiers_" .. w)
    end
    place(village.name .. "_gate")
end
for _, pair in ipairs(pairs_of_villages) do
    place(pair[1] .. "_" .. pair[2] .. "_envoys")
end
place("almanac")
place("sun")

-- caravans: a surplus sends food to the next village, then the caravan is gone.
-- The systems below walk it there while its machine counts the road.
register.component("base:goal", { x = 0, z = 0, speed = 5 })
for _, axis in ipairs({ "x", "z" }) do
    register.system("base:walk_" .. axis, {
        with = { place = "engine:position", goal = "base:goal" },
        run = behavior.move { value = "place." .. axis, to = "goal." .. axis, speed = "goal.speed" },
    })
end

for i, village in ipairs(villages) do
    local next_village = villages[i % #villages + 1]
    local v, w = village.name, next_village.name
    register.machine(event(v .. "_trading"), {
        with = { road = "base:road" },
        initial = "travelling",
        states = {
            travelling = {
                run = behavior.move { value = "road.done", to = "road.there", speed = "road.pace" },
                done = "arrived",
            },
            arrived = { emit = event(v .. "_caravan_reaches_" .. w), destroy = true },
        },
    })
    register.entity(event(v .. "_caravan"), {
        components = {
            ["base:road"] = { pace = 0.4 },
            ["engine:position"] = at(village.x, village.z),
            ["base:goal"] = at(next_village.x, next_village.z),
        },
        machine = event(v .. "_trading"),
        look = event("caravan_" .. v),
    })
    rule(v .. "_trade_with_" .. w, v .. "_caravan_reaches_" .. w, w .. "_gets_loot", w .. "_granary")
end

include("npcs.lua")
for _, name in ipairs(realm.people) do
    place(name)
end
for _, name in ipairs(realm.councils) do
    place(name)
end
register.scene("base:realm", { entities = entities })

-- storms: every couple of months the almanac pulls a scene in, and its frost, which
-- burns full granaries, leaves by itself
register.machine("base:cold", {
    with = clock,
    initial = "gathering",
    states = {
        gathering = { run = wait, done = "blizzard" },
        blizzard = { emit = "base:blizzard", run = pass, done = "thaw" },
        thaw = { emit = "base:thaw", destroy = true },
    },
})
register.entity("base:frost", {
    components = { ["base:clock"] = { rate = 0.5 }, ["engine:position"] = at(0, 1.5) },
    machine = "base:cold",
    look = "base:frost",
})
register.scene("base:winter", { entities = { { name = "frost", type = "base:frost" } } })
register.rule("base:winter_comes", { on = "base:first_snow", scene = "base:winter" })
for _, village in ipairs(villages) do
    rule(village.name .. "_freezes", "blizzard", village.name .. "_is_looted", village.name .. "_granary")
end

-- what goes on in the villages, tick by tick
for _, village in ipairs(villages) do
    local v, here = village.name, village.title
    local function doing(machine, state, text)
        register.activity(event(v .. machine), state, text)
    end
    local food = " ({food%}% de comida)."
    for state, text in pairs({
        farming = "O celeiro da " .. here .. " enche",
        filling = "O celeiro da " .. here .. " recebe mantimentos",
        filling_untended = "O celeiro da " .. here .. " recebe mantimentos",
        rich = "A " .. here .. " consome o celeiro",
        rich_again = "A " .. here .. " consome o celeiro",
        rich_untended = "A " .. here .. " consome o celeiro sem ninguém plantar",
        gift_untended = "A " .. here .. " consome o celeiro sem ninguém plantar",
        hungry = "A " .. here .. " replanta o celeiro",
        stalled = "Os campos da " .. here .. " estão parados",
        famine = "A " .. here .. " passa fome com os campos parados",
        -- a sacking or a storm
        burning = "O celeiro da " .. here .. " sofre perdas",
        burning_untended = "O celeiro da " .. here .. " sofre perdas",
    }) do
        doing("_economy", state, text .. food)
    end
    for _, w in ipairs(others(village)) do
        local troop = "A tropa da " .. here
        local waits = troop .. " destinada à " .. title(w) .. " guarda a casa."
        doing("_army_" .. w, "home", waits)
        doing("_army_" .. w, "returned", waits)
        doing("_army_" .. w, "marching",
            troop .. " marcha contra a " .. title(w) .. " ({done%}% do caminho).")
        doing("_army_" .. w, "striking",
            troop .. " volta da " .. title(w) .. " (faltam {done%}%).")
    end
end
for _, pair in ipairs(pairs_of_villages) do
    local a, b = pair[1], pair[2]
    local both = title(a) .. " e " .. title(b)
    local function doing(state, text)
        register.activity(event(a .. "_" .. b .. "_relation"), state, text)
    end
    -- a state that is timed has a second one, where it waits
    local function lasting(state, text)
        doing(state, text)
        doing(state .. "_waiting", text)
    end
    for _, side in ipairs({ a, b }) do
        lasting(side .. "_resenting", title(side) .. " guarda rancor em silêncio.")
    end
    doing("neutral", both .. " se observam.")
    doing("wary", both .. " desconfiam uma da outra.")
    lasting("truce", both .. " respeitam a trégua.")
    for _, side in ipairs({ { a, b }, { b, a } }) do
        local from, to = side[1], side[2]
        doing(from .. "_heard", title(to) .. " ouve a declaração da " .. title(from) .. ".")
        doing(from .. "_charms", title(from) .. " negocia com a " .. title(to) .. ".")
        lasting(from .. "_raids", title(from) .. " está em guerra contra a " .. title(to) .. ".")
        lasting(from .. "_grudge", title(from) .. " guarda rancor da " .. title(to) .. ".")
    end
end
for i, village in ipairs(villages) do
    local next_village = villages[i % #villages + 1]
    register.activity(event(village.name .. "_trading"), "travelling",
        "A caravana da " .. village.title .. " segue para a " .. next_village.title ..
        " ({done%}% do caminho).")
end

-- what the log tells about the villages; people are told in npcs.lua
local function tell(name, text)
    register.message(event(name), text)
end
for _, village in ipairs(villages) do
    local v, here = village.name, village.title
    tell(v .. "_surplus", "O celeiro da " .. here .. " está cheio.")
    tell(v .. "_hungry", "A " .. here .. " passa fome.")
    for _, w in ipairs(others(village)) do
        tell(v .. "_army_" .. w .. "_left",
            "A tropa da " .. here .. " parte contra a " .. title(w) .. ".")
        tell(v .. "_army_" .. w .. "_home",
            "A tropa da " .. here .. " volta da " .. title(w) .. " para casa.")
    end
    for _, w in ipairs(others(village)) do
        local there = title(w)
        tell(v .. "_repels_" .. w, "A " .. here .. " rechaça o ataque da " .. there .. ".")
        tell(v .. "_loots_" .. w, "A " .. here .. " rompe as muralhas e saqueia a " .. there .. "!")
        tell(v .. "_swears_revenge_on_" .. w, "A " .. here .. " jura vingança contra a " .. there .. ".")
        tell(v .. "_charms_" .. w,
            "O charme da nobreza da " .. here .. " traz a " .. there .. " à mesa de conversa.")
    end
end
for _, pair in ipairs(pairs_of_villages) do
    tell(pair[1] .. "_" .. pair[2] .. "_truce",
        title(pair[1]) .. " e " .. title(pair[2]) .. " fazem uma trégua.")
end
for i, village in ipairs(villages) do
    local next_village = villages[i % #villages + 1]
    tell(village.name .. "_caravan_reaches_" .. next_village.name,
        "Uma caravana da " .. village.title .. " chega à " .. next_village.title .. ".")
end
tell("first_snow", "O tempo vira.")
tell("blizzard", "Uma tempestade castiga o reino.")
tell("dawn", "Amanhece.")
tell("noon", "Meio-dia.")
tell("dusk", "Anoitece.")
tell("fair_time", "Os sinos chamam para a feira.")
-- the other hours say nothing of their own
for _, name in ipairs({ "first_light", "work_time", "afternoon", "evening", "bedtime" }) do
    tell(name, "")
end
for state, text in pairs(sky) do
    register.activity("base:daylight", state, text)
end

include("roles.lua")
