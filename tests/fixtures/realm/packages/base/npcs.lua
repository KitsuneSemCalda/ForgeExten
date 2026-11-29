-- The people of the villages. Everyone has a code of their own, an office and
-- a state of body and purse, and decides by them:
--   thirst and hunger interrupt whatever they are doing, and an empty purse
--   sends them to work before they can eat;
--   the noble answers a hungry village by buying grain, or by going to war when
--   the purse does not allow it;
--   the farmer tends the fields, the soldier passes the march on, the merchant
--   sends the caravan and the healer treats the sick: a village does without
--   whatever its people cannot do.
-- Someone who dies is succeeded only by a child, who waits for it. Without one
-- the office stays empty for good.

local villages, event, rule, timed = realm.villages, realm.event, realm.rule, realm.timed
local wait, pass = realm.wait, realm.pass

register.component("base:identity", { code = 0, village = 0 })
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

-- The machine of an office in a village. An heir has the same life, but only
-- starts it when the one before them dies.
local function life(v, office, heir)
    local id = v .. "_" .. office .. (heir and "_heir" or "")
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
    states.dead = { emit = event(id .. "_dies"), destroy = true }

    if heir then
        states.heir = { on = { [event(v .. "_" .. office .. "_succeeds")] = back } }
    end
    register.machine(event(id), { with = with, initial = heir and "heir" or "idle", states = states })
    return event(id)
end

local trades = {
    -- a noble only stops collecting rents well past what grain costs
    noble = { rank = 2, money = 80, wage = 6, upkeep = 3, enough = 90 },
    farmer = { rank = 0, money = 30, wage = 18, upkeep = 2 },
    soldier = { rank = 0, money = 35, wage = 40, upkeep = 2 },
    merchant = { rank = 1, money = 50, wage = 25, upkeep = 3 },
    healer = { rank = 1, money = 60, wage = 40, upkeep = 1 },
}
local order = { "noble", "farmer", "soldier", "merchant", "healer" }

-- who has a child to leave the office to
local children = {
    red = { noble = true, farmer = true },
    green = { farmer = true, soldier = true },
    blue = { noble = true, merchant = true },
}

local code = 0
local holders = {} -- holders[village][office]: types of the holder and the child

for i, village in ipairs(villages) do
    local v = village.name
    holders[v] = {}
    for j, office in ipairs(order) do
        holders[v][office] = {}
        local trade = trades[office]
        local function person(heir)
            code = code + 1
            local name = string.format("%s_%04d", v, code)
            register.entity(event(name), {
                components = {
                    ["base:identity"] = { code = code, village = i },
                    ["base:social"] = { rank = trade.rank },
                    ["base:purse"] = {
                        money = trade.money, wage = trade.wage, upkeep = trade.upkeep,
                        enough = trade.enough,
                    },
                    -- spread out, so that they do not all drink at once
                    ["base:needs"] = { hunger = (code * 17) % 50, thirst = (code * 29) % 50 },
                    ["base:body"] = {},
                    ["base:clock"] = {},
                    ["engine:position"] = {
                        x = village.x - 2.4 + (j - 1) * 1.2,
                        z = village.z + (heir and 4.8 or 3.6),
                    },
                },
                machine = life(v, office, heir),
            })
            local list = holders[v][office]
            list[#list + 1] = name
            realm.people[#realm.people + 1] = name
        end
        person(false)
        if children[v][office] then
            person(true)
        end
    end
end

-- Sends `send` to whoever holds, or will hold, the office.
local function tell(v, office, on, send)
    for _, name in ipairs(holders[v][office]) do
        rule(on .. "_to_" .. name, on, send, name)
    end
end

for _, village in ipairs(villages) do
    local v = village.name
    local granary = v .. "_granary"

    -- what the village does to its people
    tell(v, "noble", v .. "_hungry", v .. "_hungry")
    tell(v, "merchant", v .. "_surplus", v .. "_surplus")
    for _, office in ipairs(order) do
        tell(v, office, v .. "_someone_sick", v .. "_someone_sick")
        tell(v, office, v .. "_cure", v .. "_cure")
        if children[v][office] then
            -- a child who dies before inheriting just leaves no one behind
            rule(v .. "_" .. office .. "_heir_of", v .. "_" .. office .. "_dies",
                v .. "_" .. office .. "_succeeds", holders[v][office][2])
        end
    end
    for _, office in ipairs({ "farmer", "soldier", "merchant" }) do
        tell(v, office, "blizzard", v .. "_frostbite")
    end
    for _, other in ipairs(villages) do
        local w = other.name
        if w ~= v then
            tell(v, "farmer", w .. "_loots_" .. v, v .. "_sacked")
            tell(v, "soldier", w .. "_loots_" .. v, v .. "_sacked")
            -- the order to march reaches the army through the soldier
            tell(v, "soldier", v .. "_march_on_" .. w, v .. "_march_on_" .. w)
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
