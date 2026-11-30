-- The people of the villages. Everyone has a code and a sheet of their own, an
-- office and a state of body and purse, and decides by them:
--   thirst and hunger interrupt whatever they are doing, and an empty purse
--   sends them to work before they can eat;
--   the noble answers a hungry village by buying grain, or by going to war when
--   the purse does not allow it;
--   the farmer tends the fields, the soldier passes the march on, the merchant
--   sends the caravan and the healer treats the sick: a village does without
--   whatever its people cannot do.
-- Someone who dies is succeeded only by a child, who waits for it and then
-- takes the office the times call for: a family with a fortune makes a noble;
-- else a village sacked in the last half minute, a soldier; else the last thing
-- heard, a farmer for hunger and a merchant for surplus; and if nothing
-- happened, the family's trade.
-- The parent's office stays empty when the child takes another. Without a child
-- it stays empty for good.

local villages, event, rule, timed = realm.villages, realm.event, realm.rule, realm.timed
local wait, pass = realm.wait, realm.pass

-- The sheet. father and mother are codes; 0 is someone the story never met.
register.component("base:person", {
    code = 0, village = 0, name = "", surname = "", female = false,
    age = 0, oldest = 200, ageing = 0.0166667, -- a year a minute
    father = 0, mother = 0, fortune = 0, noble_fortune = 60,
})
register.component("base:body", {
    health = 100, full = 100, dead = 0, critical = 15, wounded = 35,
    bleed = 60, ail = 5, heal = 40,
})
register.component("base:needs", {
    hunger = 0, thirst = 0, zero = 0, max = 100,
    hunger_rate = 5, thirst_rate = 4, hungry = 60, thirsty = 60,
    eating = 80, drinking = 120,
})
register.component("base:purse", {
    money = 40, zero = 0, max = 100, wage = 20, upkeep = 2, spending = 40,
    broke = 5, poor = 15, enough = 50, rich = 60,
})
-- rank: 0 serves, 1 keeps a trade, 2 is noble
register.component("base:social", { rank = 0 })

local order = { "noble", "farmer", "soldier", "merchant", "healer" }
local trades = {
    -- a noble only stops collecting rents well past what grain costs
    noble = { rank = 2, money = 80, wage = 6, upkeep = 3, enough = 90 },
    farmer = { rank = 0, money = 30, wage = 18, upkeep = 2, enough = 50 },
    soldier = { rank = 0, money = 35, wage = 40, upkeep = 2, enough = 50 },
    merchant = { rank = 1, money = 50, wage = 25, upkeep = 3, enough = 50 },
    healer = { rank = 1, money = 60, wage = 40, upkeep = 1, enough = 50 },
}
local terms = { "wage", "upkeep", "enough", "rank" }

-- what each trade pays, for whoever takes it up during the game
for _, office in ipairs(order) do
    local pay = { instant = 1000000 }
    for _, term in ipairs(terms) do
        pay[term] = trades[office][term]
    end
    register.component("base:pay_" .. office, pay)
end

-- how long ago the child's village was sacked, from 0 to forgotten
register.component("base:memory", {
    age = 0, zero = 0, forgotten = 1, fading = 0.0333333, instant = 1000000,
})

register.system("base:grow_older", {
    with = { person = "base:person" },
    run = behavior.move { value = "person.age", to = "person.oldest", speed = "person.ageing" },
})

for _, name in ipairs({ "hunger", "thirst" }) do
    register.system("base:grow_" .. name, {
        with = { needs = "base:needs" },
        run = behavior.move {
            value = "needs." .. name, to = "needs.max", speed = "needs." .. name .. "_rate",
        },
    })
end
register.system("base:cost_of_living", {
    with = { purse = "base:purse" },
    run = behavior.move { value = "purse.money", to = "purse.zero", speed = "purse.upkeep" },
})

local with = {
    body = "base:body", needs = "base:needs", purse = "base:purse", clock = "base:clock",
    person = "base:person", social = "base:social", memory = "base:memory",
    noble = "base:pay_noble", farmer = "base:pay_farmer", soldier = "base:pay_soldier",
    merchant = "base:pay_merchant", healer = "base:pay_healer",
}

-- the first that holds wins, so this is the order of what matters most
local function urges()
    return {
        { value = "needs.thirst", at_least = "needs.thirsty", to = "drinking" },
        { value = "purse.money", at_most = "purse.broke", to = "working" },
        { value = "needs.hunger", at_least = "needs.hungry", to = "eating" },
        { value = "purse.money", at_most = "purse.poor", to = "working" },
    }
end

local function merged(...)
    local result = {}
    for _, source in ipairs({ ... }) do
        for key, value in pairs(source) do
            result[key] = value
        end
    end
    return result
end

-- What each office adds to a common life. `duties` are heard while free,
-- `harms` in any state of health, and `back` is the state that follows a cure.
local offices = {}

offices.noble = function(v, states)
    -- decides what to do about a hungry village
    states.deciding = {
        when = {
            { value = "purse.money", at_least = "purse.rich", to = "buying" },
            { value = "body.health", at_most = "body.wounded", to = "idle" },
        },
        run = realm.rewind,
        done = "weighing",
    }
    states.weighing = { run = wait, done = "war" }
    states.war = { emit = event(v .. "_declares_war"), run = pass, done = "idle" }
    states.buying = {
        emit = event(v .. "_buys_grain"),
        run = behavior.move { value = "purse.money", to = "purse.zero", speed = "purse.spending" },
        done = "idle",
    }
    return { [event(v .. "_hungry")] = "deciding" }, {}, "idle"
end

offices.farmer = function(v, states)
    states.back = { emit = event(v .. "_fields_tended"), run = pass, done = "idle" }
    return {}, {
        [event(v .. "_sacked")] = "wounded",
        [event(v .. "_frostbite")] = "wounded",
    }, "back"
end

offices.soldier = function(v, states)
    local duties = {}
    for _, other in ipairs(villages) do
        local w = other.name
        if w ~= v then
            duties[event(v .. "_march_on_" .. w)] = "mustering_" .. w
            states["mustering_" .. w] = {
                emit = event(v .. "_orders_" .. w), run = pass, done = "idle",
            }
        end
    end
    return duties, {
        [event(v .. "_sacked")] = "wounded",
        [event(v .. "_frostbite")] = "wounded",
    }, "idle"
end

offices.merchant = function(v, states)
    timed(states, "loading", "departing")
    states.departing = { emit = event(v .. "_caravan_departs"), run = pass, done = "idle" }
    return { [event(v .. "_surplus")] = "loading" },
        { [event(v .. "_frostbite")] = "wounded" }, "idle"
end

offices.healer = function(v, states)
    timed(states, "treating", "curing")
    states.curing = { emit = event(v .. "_cure"), run = pass, done = "idle" }
    return { [event(v .. "_someone_sick")] = "treating" }, {}, "idle"
end

-- A copy of `source` whose state names, and the targets in it, belong to
-- `office`, added to `states`.
local function adopt(states, office, source)
    local function renamed(name)
        return office .. "_" .. name
    end
    for name, state in pairs(source) do
        local copy = merged(state)
        if state.done then
            copy.done = renamed(state.done)
        end
        if state.on then
            copy.on = {}
            for heard, target in pairs(state.on) do
                copy.on[heard] = renamed(target)
            end
        end
        if state.when then
            copy.when = {}
            for i, condition in ipairs(state.when) do
                copy.when[i] = merged(condition, { to = renamed(condition.to) })
            end
        end
        states[renamed(name)] = copy
    end
end

-- The life of someone of `office` in village `v`, and the state that follows a
-- cure. Dying emits `dies`.
local function life(v, office, dies)
    local states = {}
    local duties, harms, back = offices[office](v, states)

    states.idle = { when = urges(), on = merged(duties, harms) }
    states.working = {
        when = {
            { value = "needs.thirst", at_least = "needs.thirsty", to = "drinking_at_work" },
            { value = "purse.money", at_least = "purse.enough", to = "idle" },
        },
        run = behavior.move { value = "purse.money", to = "purse.max", speed = "purse.wage" },
        done = "idle",
        on = merged(duties, harms),
    }
    states.eating = {
        run = behavior.move { value = "needs.hunger", to = "needs.zero", speed = "needs.eating" },
        done = "idle",
        on = harms,
    }
    states.drinking = {
        run = behavior.move { value = "needs.thirst", to = "needs.zero", speed = "needs.drinking" },
        done = "idle",
        on = harms,
    }

    -- a drink does not end the shift
    states.drinking_at_work = {
        run = states.drinking.run, done = "working", on = harms,
    }

    local cure = { [event(v .. "_cure")] = "healing" }
    states.wounded = {
        emit = office == "farmer" and event(v .. "_fields_idle") or nil,
        run = behavior.move { value = "body.health", to = "body.wounded", speed = "body.bleed" },
        done = "sick",
    }
    states.sick = {
        emit = event(v .. "_someone_sick"),
        when = { { value = "body.health", at_most = "body.critical", to = "critical" } },
        run = behavior.move { value = "body.health", to = "body.dead", speed = "body.ail" },
        on = cure,
    }
    -- calls for the healer a second and last time
    states.critical = {
        emit = event(v .. "_someone_sick"),
        run = behavior.move { value = "body.health", to = "body.dead", speed = "body.ail" },
        done = "dead",
        on = cure,
    }
    states.healing = {
        run = behavior.move { value = "body.health", to = "body.full", speed = "body.heal" },
        done = back,
    }
    states.dead = { emit = dies, destroy = true }
    return states, back
end

-- What a child remembers of the village while waiting, and the office it leads
-- to. A sacking drowns out everything else until it fades.
local memories = {
    { name = "heir", heard = nil },
    { name = "heir_hunger", heard = "hungry", office = "farmer" },
    { name = "heir_plenty", heard = "surplus", office = "merchant" },
    { name = "heir_war", heard = "sacked", office = "soldier" },
}

-- The states of someone who waits for a parent and then chooses an office.
local function inheritance(states, v, id, family, possible, starts)
    for _, memory in ipairs(memories) do
        local choosing = "choosing_" .. memory.name
        local on = { [event(id .. "_succeeds")] = choosing }
        if memory.name ~= "heir_war" then
            for _, other in ipairs(memories) do
                if other.heard and other.name ~= memory.name then
                    on[event(v .. "_" .. other.heard)] = other.name
                end
            end
        end
        states[memory.name] = { on = on }
        if memory.name == "heir_war" then
            states.heir_war = {
                on = on,
                run = behavior.move {
                    value = "memory.age", to = "memory.zero", speed = "memory.instant",
                },
                done = "heir_war_fading",
            }
            states.heir_war_fading = {
                -- another sacking starts it over
                on = merged(on, { [event(v .. "_sacked")] = "heir_war" }),
                run = behavior.move {
                    value = "memory.age", to = "memory.forgotten", speed = "memory.fading",
                },
                done = "heir",
            }
        end
        states[choosing] = {
            when = {
                { value = "person.fortune", at_least = "person.noble_fortune", to = "take_noble" },
            },
            run = pass,
            done = "take_" .. (memory.office or family),
        }
    end
    -- the terms of the trade are taken on one at a time
    for _, office in ipairs(possible) do
        local name = "take_" .. office
        for i, term in ipairs(terms) do
            local holder = term == "rank" and "social" or "purse"
            states[name] = {
                emit = i == 1 and event(id .. "_becomes_" .. office) or nil,
                run = behavior.move {
                    value = holder .. "." .. term, to = office .. "." .. term,
                    speed = office .. ".instant",
                },
                done = i < #terms and "take_" .. office .. "_" .. (i + 1) or starts[office],
            }
            name = "take_" .. office .. "_" .. (i + 1)
        end
    end
end

-- Who lives in each village, by office. Each may have a child, and the child
-- one of their own. fortune is what the family has behind it.
local families = {
    red = {
        noble = { surname = "Albuquerque", fortune = 80,
            { "Amélia", true, 52 }, { "Duarte", false, 24 }, { "Leonor", true, 4 } },
        farmer = { surname = "Moleiro", fortune = 20,
            { "Bento", false, 47 }, { "Rui", false, 22 }, { "Inês", true, 3 } },
        soldier = { surname = "Brandão", fortune = 10, { "Vasco", false, 33 } },
        merchant = { surname = "Seixas", fortune = 40, { "Brites", true, 38 } },
        healer = { surname = "Arruda", fortune = 30, { "Catarina", true, 55 } },
    },
    green = {
        noble = { surname = "Sampaio", fortune = 90, { "Afonso", false, 44 } },
        farmer = { surname = "Pereira", fortune = 10,
            { "Clara", true, 41 }, { "Tomé", false, 19 }, { "Rosa", true, 2 } },
        soldier = { surname = "Ferreira", fortune = 70,
            { "Gaspar", false, 39 }, { "Beatriz", true, 17 } },
        merchant = { surname = "Lacerda", fortune = 50, { "Simão", false, 36 } },
        healer = { surname = "Nogueira", fortune = 20, { "Violante", true, 48 } },
    },
    blue = {
        noble = { surname = "Vasconcelos", fortune = 40,
            { "Henrique", false, 58 }, { "Isabel", true, 25 } },
        farmer = { surname = "Tavares", fortune = 10, { "Mateus", false, 31 } },
        soldier = { surname = "Queiroz", fortune = 20, { "Filipa", true, 29 } },
        merchant = { surname = "Carvalho", fortune = 30,
            { "Joana", true, 43 }, { "Lucas", false, 21 }, { "Marta", true, 5 } },
        healer = { surname = "Pimentel", fortune = 30, { "Álvaro", false, 61 } },
    },
}

local code = 0
local people = {} -- people[village]: { type, offices they may hold }

for i, village in ipairs(villages) do
    local v = village.name
    people[v] = {}
    for j, family in ipairs(order) do
        local line = families[v][family]
        local parent
        for generation, someone in ipairs(line) do
            code = code + 1
            local name, female = string.format("%s_%04d", v, code), someone[2]
            local trade = trades[family]

            -- the first of a line holds the family's office; the others choose
            local possible = { family }
            if generation > 1 then
                for _, office in ipairs({ "noble", "farmer", "soldier", "merchant" }) do
                    if office ~= family then
                        possible[#possible + 1] = office
                    end
                end
            end
            local states, starts = {}, {}
            for _, office in ipairs(possible) do
                local own, back = life(v, office, event(name .. "_dies"))
                adopt(states, office, own)
                starts[office] = office .. "_" .. back
            end
            if generation > 1 then
                inheritance(states, v, name, family, possible, starts)
            end
            register.machine(event(name .. "_life"), {
                with = with,
                initial = generation > 1 and "heir" or family .. "_idle",
                states = states,
            })

            register.entity(event(name), {
                components = {
                    ["base:person"] = {
                        code = code, village = i, name = someone[1], surname = line.surname,
                        female = female, age = someone[3], fortune = line.fortune,
                        father = parent and not parent.female and parent.code or 0,
                        mother = parent and parent.female and parent.code or 0,
                    },
                    ["base:social"] = { rank = trade.rank },
                    ["base:purse"] = {
                        money = trade.money, wage = trade.wage, upkeep = trade.upkeep,
                        enough = trade.enough,
                    },
                    ["base:pay_noble"] = {},
                    ["base:pay_farmer"] = {},
                    ["base:pay_soldier"] = {},
                    ["base:pay_merchant"] = {},
                    ["base:pay_healer"] = {},
                    ["base:memory"] = {},
                    -- spread out, so that they do not all drink at once
                    ["base:needs"] = { hunger = (code * 17) % 50, thirst = (code * 29) % 50 },
                    ["base:body"] = {},
                    ["base:clock"] = {},
                    ["engine:position"] = {
                        x = village.x - 2.4 + (j - 1) * 1.2,
                        z = village.z + 2.4 + generation * 1.2,
                    },
                },
                machine = event(name .. "_life"),
            })

            people[v][#people[v] + 1] = { type = name, offices = possible }
            realm.people[#realm.people + 1] = name
            if parent then
                rule(parent.name .. "_leaves_" .. name, parent.name .. "_dies",
                    name .. "_succeeds", name)
            end
            parent = { name = name, code = code, female = female }
        end
    end
end

-- Sends `send` to everyone who holds, or may come to hold, one of `offices`.
local function tell(v, offices_told, on, send)
    for _, someone in ipairs(people[v]) do
        local concerned = false
        for _, office in ipairs(someone.offices) do
            for _, told in ipairs(offices_told) do
                concerned = concerned or office == told
            end
        end
        if concerned then
            rule(on .. "_to_" .. someone.type, on, send, someone.type)
        end
    end
end

for _, village in ipairs(villages) do
    local v = village.name
    local granary = v .. "_granary"

    -- what the village does to its people; children also remember these
    tell(v, { "noble" }, v .. "_hungry", v .. "_hungry")
    tell(v, { "merchant" }, v .. "_surplus", v .. "_surplus")
    tell(v, order, v .. "_someone_sick", v .. "_someone_sick")
    tell(v, order, v .. "_cure", v .. "_cure")
    tell(v, { "farmer", "soldier", "merchant" }, "blizzard", v .. "_frostbite")
    for _, other in ipairs(villages) do
        local w = other.name
        if w ~= v then
            tell(v, { "farmer", "soldier" }, w .. "_loots_" .. v, v .. "_sacked")
            -- the order to march reaches the army through a soldier
            tell(v, { "soldier" }, v .. "_march_on_" .. w, v .. "_march_on_" .. w)
            rule(v .. "_musters_on_" .. w, v .. "_orders_" .. w, v .. "_march_on_" .. w,
                v .. "_soldiers")
        end
    end

    -- what the people do to their village
    rule(v .. "_fields_stop", v .. "_fields_idle", v .. "_fields_idle", granary)
    rule(v .. "_fields_resume", v .. "_fields_tended", v .. "_fields_tended", granary)
    rule(v .. "_grain_bought", v .. "_buys_grain", v .. "_gets_loot", granary)
    register.rule(event(v .. "_sends_caravan"), {
        on = event(v .. "_caravan_departs"), spawn = event(v .. "_caravan"),
    })
end
