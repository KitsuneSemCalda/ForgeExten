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
-- That choice is only open while someone else answers for the parent's office;
-- otherwise the child takes it. Without a child it stays empty for good.

local villages, event, rule, timed = realm.villages, realm.event, realm.rule, realm.timed
local wait, pass, title = realm.wait, realm.pass, realm.title

-- The sheet. father and mother are codes; 0 is someone the story never met.
register.component("base:person", {
    code = 0, village = 0, name = "", surname = "", female = false,
    age = 0, oldest = 200, ageing = 0.0068493, -- a year each 365 days
    lifespan = 65, -- the age at which old age takes them
    father = 0, mother = 0, fortune = 0, noble_fortune = 60,
})
register.component("base:body", {
    health = 100, full = 100, dead = 0, critical = 15, wounded = 35,
    bleed = 60, ail = 5, heal = 40,
})
register.component("base:needs", {
    hunger = 0, thirst = 0, zero = 0, max = 100,
    -- 60 is reached in a day; at table it goes in an hour or two
    hunger_rate = 150, thirst_rate = 150, hungry = 60, thirsty = 60,
    eating = 3600, drinking = 3600,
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
    noble = { rank = 2, money = 80, wage = 4, upkeep = 3, enough = 90 },
    farmer = { rank = 0, money = 30, wage = 18, upkeep = 2, enough = 50 },
    soldier = { rank = 0, money = 35, wage = 30, upkeep = 2, enough = 50 },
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
    since = 0, zero = 0, forgotten = 1, fading = 0.0333333, instant = 1000000,
})
register.component("base:attributes", {
    strength = 5, agility = 5, dexterity = 5, defense = 5, charm = 5,
})
-- derived at boot: attack = strength + dexterity, guard = defense + agility + 3.
-- militia is the guard left on the walls when the soldier cannot hold them.
register.component("base:power", { attack = 10, guard = 10, militia = 14 })
-- the blow of whoever sacked the village
register.component("base:foe", { blow = 0 })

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
    attributes = "base:attributes", power = "base:power", foe = "base:foe",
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
    states.war = {
        emit = { name = event(v .. "_declares_war"), carry = "attributes.charm" },
        run = pass,
        done = "idle",
    }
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
        [event(v .. "_sacked")] = { to = "struck", store = "foe.blow" },
        [event(v .. "_frostbite")] = "wounded",
    }, "back"
end

offices.soldier = function(v, states, id)
    local duties = {}
    for _, other in ipairs(villages) do
        local w = other.name
        if w ~= v then
            duties[event(v .. "_march_on_" .. w)] = "mustering_" .. w
            states["mustering_" .. w] = {
                emit = event(id .. "_marches_on_" .. w), run = pass, done = "ordering_" .. w,
            }
            local order = { name = event(v .. "_orders_" .. w), carry = "power.attack" }
            states["ordering_" .. w] = { emit = order, run = pass, done = "idle" }
            -- the order for the other troop may come before this one is passed on
            for _, other_village in ipairs(villages) do
                local x = other_village.name
                if x ~= v and x ~= w then
                    states["mustering_" .. w].on =
                        { [event(v .. "_march_on_" .. x)] = "mustering_" .. x .. "_after_" .. w }
                    states["ordering_" .. w].on =
                        { [event(v .. "_march_on_" .. x)] = "mustering_" .. x }
                    states["mustering_" .. x .. "_after_" .. w] = {
                        emit = event(id .. "_marches_on_" .. x),
                        run = pass,
                        done = "ordering_" .. w .. "_before_" .. x,
                    }
                    states["ordering_" .. w .. "_before_" .. x] =
                        { emit = order, run = pass, done = "ordering_" .. x }
                end
            end
        end
    end
    return duties, {
        [event(v .. "_sacked")] = { to = "struck", store = "foe.blow" },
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
                if type(target) == "table" then
                    copy.on[heard] = merged(target, { to = renamed(target.to) })
                else
                    copy.on[heard] = renamed(target)
                end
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

-- The life of `id`, someone of `office` in village `v`, and the state that
-- follows a cure.
local function life(v, office, id)
    local states = {}
    local duties, harms, back = offices[office](v, states, id)
    -- asked by a child whether the office would be left empty
    local who = event(v .. "_who_is_" .. office)

    -- night is for sleeping, though a call or a question still wakes
    local dusk = { [event("dusk")] = "sleeping" }
    states.idle = { when = urges(), on = merged(duties, harms, dusk, { [who] = "answering" }) }
    states.working = {
        when = {
            { value = "needs.thirst", at_least = "needs.thirsty", to = "drinking_at_work" },
            { value = "purse.money", at_least = "purse.enough", to = "idle" },
        },
        run = behavior.move { value = "purse.money", to = "purse.max", speed = "purse.wage" },
        done = "idle",
        on = merged(duties, harms, dusk, { [who] = "answering_at_work" }),
    }
    local has = event(v .. "_has_" .. office)
    states.answering = { emit = has, run = pass, done = "idle", on = harms }
    states.answering_at_work = { emit = has, run = pass, done = "working", on = harms }
    -- whoever is well takes up the post again, even if another one fell
    if office == "soldier" then
        states.idle.emit = { name = event(v .. "_guard_up"), carry = "power.guard" }
    elseif office == "farmer" then
        states.idle.emit = event(v .. "_fields_tended")
    end
    -- a meal or a drink does not make anyone deaf: duties are heard and the
    -- child's question is answered
    local function at_table(answer)
        return merged(duties, harms, dusk, { [who] = answer })
    end
    states.eating = {
        run = behavior.move { value = "needs.hunger", to = "needs.zero", speed = "needs.eating" },
        done = "idle",
        on = at_table("answering"),
    }
    states.drinking = {
        run = behavior.move { value = "needs.thirst", to = "needs.zero", speed = "needs.drinking" },
        done = "idle",
        on = at_table("answering"),
    }

    states.sleeping = {
        on = merged(duties, harms, { [who] = "answering_asleep", [event("dawn")] = "idle" }),
    }
    states.answering_asleep = { emit = has, run = pass, done = "sleeping", on = harms }

    -- a drink does not end the shift
    states.drinking_at_work = {
        run = states.drinking.run, done = "working", on = at_table("answering_at_work"),
    }

    -- the blow of a sacking wounds only if it gets past the guard
    states.struck = {
        when = { { value = "foe.blow", at_least = "power.guard", to = "wounded" } },
        run = pass,
        done = "resisted",
    }
    states.resisted = { emit = event(id .. "_resisted"), run = pass, done = "idle" }

    local cure = { [event(v .. "_cure")] = "healing" }
    states.wounded = { emit = event(id .. "_wounded"), run = pass, done = "bleeding" }
    states.bleeding = {
        run = behavior.move { value = "body.health", to = "body.wounded", speed = "body.bleed" },
        done = "sick",
    }
    -- what the village loses while they are down
    if office == "farmer" then
        states.bleeding.emit = event(v .. "_fields_idle")
    elseif office == "soldier" then
        states.bleeding.emit = { name = event(v .. "_guard_down"), carry = "power.militia" }
    end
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
    states.dead = { emit = event(id .. "_dies_" .. office), destroy = true }

    -- old age comes before anything else, whatever they are doing
    for name, state in pairs(states) do
        if name ~= "dead" then
            local when = { { value = "person.age", at_least = "person.lifespan", to = "passing" } }
            for _, condition in ipairs(state.when or {}) do
                when[#when + 1] = condition
            end
            local copy = merged(state)
            copy.when = when
            states[name] = copy
        end
    end
    -- the post is left as when someone bleeds
    states.passing = { run = pass, done = "dead", emit = states.bleeding.emit }
    return states, back
end

-- What a child remembers of the village while waiting, and the office it leads
-- to. A sacking drowns out everything else until it fades.
local memories = {
    { name = "heir" },
    { name = "heir_hunger", heard = "hungry", office = "farmer" },
    { name = "heir_plenty", heard = "surplus", office = "merchant" },
    { name = "heir_war", heard = "sacked", office = "soldier" },
}

-- The states of someone who waits for a parent, who may hold any of `offices`,
-- and then takes an office.
local function inheritance(states, v, id, offices_left, possible, starts)
    local function succeeds(memory)
        local on = {}
        for _, office in ipairs(offices_left) do
            on[event(id .. "_succeeds_" .. office)] = "asking_" .. memory .. "_" .. office
        end
        return on
    end
    for _, memory in ipairs(memories) do
        local on = succeeds(memory.name)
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
                    value = "memory.since", to = "memory.zero", speed = "memory.instant",
                },
                done = "heir_war_fading",
            }
            states.heir_war_fading = {
                -- another sacking starts it over
                on = merged(on, { [event(v .. "_sacked")] = "heir_war" }),
                run = behavior.move {
                    value = "memory.since", to = "memory.forgotten", speed = "memory.fading",
                },
                done = "heir",
            }
        end
        for _, left in ipairs(offices_left) do
            local choosing = "choosing_" .. memory.name .. "_" .. left
            -- if no one else answers for the parent's office, the child takes it
            timed(states, "asking_" .. memory.name .. "_" .. left, "take_" .. left,
                event(id .. "_wants_" .. left), { [event(v .. "_has_" .. left)] = choosing })
            states[choosing] = {
                when = {
                    { value = "person.fortune", at_least = "person.noble_fortune",
                        to = "take_noble" },
                },
                run = pass,
                done = "take_" .. (memory.office or left),
            }
        end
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

-- a second farmer and soldier in each village, without children: while they
-- live, the children of others are free to choose
local reserves = {
    red = { farmer = { surname = "Fontes", { "Dinis", false, 27 } },
        soldier = { surname = "Rocha", { "Aldara", true, 24 } } },
    green = { farmer = { surname = "Campos", { "Nuno", false, 34 } },
        soldier = { surname = "Pires", { "Mécia", true, 30 } } },
    blue = { farmer = { surname = "Serrano", { "Urraca", true, 45 } },
        soldier = { surname = "Matos", { "Egas", false, 28 } } },
}

-- what each trade tends to be good at; each person differs a little
local gifts = {
    noble = { strength = 4, agility = 4, dexterity = 5, defense = 4, charm = 6 },
    farmer = { strength = 6, agility = 4, dexterity = 4, defense = 5, charm = 4 },
    soldier = { strength = 6, agility = 5, dexterity = 5, defense = 6, charm = 3 },
    merchant = { strength = 3, agility = 5, dexterity = 5, defense = 3, charm = 6 },
    healer = { strength = 3, agility = 4, dexterity = 6, defense = 3, charm = 5 },
}

local function attributes_of(family, code)
    local result = {}
    for i, name in ipairs({ "strength", "agility", "dexterity", "defense", "charm" }) do
        result[name] = gifts[family][name] + (code * (2 * i + 1) // 3) % 4
    end
    return result
end

local words = {
    noble = { "nobre", "nobre" },
    farmer = { "agricultor", "agricultora" },
    soldier = { "soldado", "soldada" },
    merchant = { "comerciante", "comerciante" },
    healer = { "curandeiro", "curandeira" },
}

local code = 0
-- What someone in a state is doing. The state is "office_deed", or one of
-- those of an heir.
local function doing_in(state, e)
    if state:match("^heir") then
        return "aprende o ofício da família"
    elseif state:match("^asking") then
        return "pergunta quem ocupa o posto"
    end
    if state:match("^take_") then
        return "se prepara para assumir o posto"
    end
    if state:match("^choosing_") then
        return "escolhe seu caminho"
    end
    local deed = state:match("^%a+_(.+)$")
    local deeds = {
        idle = "descansa",
        working = "trabalha (bolsa {money})",
        answering = "responde pelo posto",
        answering_at_work = "responde pelo posto",
        answering_asleep = "responde pelo posto",
        sleeping = "dorme",
        eating = "come (fome {hunger})",
        drinking = "bebe (sede {thirst})",
        drinking_at_work = "bebe no trabalho (sede {thirst})",
        struck = "enfrenta o golpe",
        resisted = "apara o golpe",
        wounded = "cai ferid" .. e,
        bleeding = "sangra (vida {health})",
        sick = "está doente (vida {health})",
        critical = "está à beira da morte (vida {health})",
        healing = "se recupera (vida {health})",
        dead = "morre",
        passing = "se despede",
        deciding = "pondera o que fazer",
        weighing = "pesa a guerra",
        war = "declara guerra",
        buying = "compra grãos",
        back = "volta aos campos",
        loading = "carrega a caravana",
        loading_waiting = "carrega a caravana",
        departing = "despacha a caravana",
        treating = "trata os doentes",
        treating_waiting = "trata os doentes",
        curing = "cura os doentes",
    }
    if deeds[deed] then
        return deeds[deed]
    end
    assert(deed:match("^mustering") or deed:match("^ordering"), "no words for state " .. state)
    return "reúne o exército"
end

local people = {} -- people[village]: { type, offices they may hold, heir }
for _, village in ipairs(villages) do
    people[village.name] = {}
end

local function say(name, text)
    register.message(event(name), text)
end

local function line_of(i, family, line, column, row)
    local v = villages[i].name
    local parent
    for generation, someone in ipairs(line) do
        code = code + 1
        local name, female = string.format("%s_%04d", v, code), someone[2]
        local trade = trades[family]
        local attributes = attributes_of(family, code)

        -- the first of a line holds the family's office; the others may take more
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
            local own, back = life(v, office, name)
            adopt(states, office, own)
            starts[office] = office .. "_" .. back
        end
        if parent then
            inheritance(states, v, name, parent.offices, possible, starts)
        end
        register.machine(event(name .. "_life"), {
            with = with,
            initial = parent and "heir" or family .. "_idle",
            states = states,
        })

        register.entity(event(name), {
            components = {
                ["base:person"] = {
                    code = code, village = i, name = someone[1], surname = line.surname,
                    female = female, age = someone[3], fortune = line.fortune or 0,
                    -- no one is born, so a village keeps its healer for some seventy years
                    lifespan = family == "healer" and someone[3] + 75
                        or math.max(someone[3] + 8, 55 + (code * 13) % 20),
                    father = parent and not parent.female and parent.code or 0,
                    mother = parent and parent.female and parent.code or 0,
                },
                ["base:attributes"] = attributes,
                ["base:power"] = {
                    attack = attributes.strength + attributes.dexterity,
                    guard = attributes.defense + attributes.agility + 3,
                },
                ["base:foe"] = {},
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
                    x = villages[i].x - 2.4 + (column - 1) * 1.2,
                    z = villages[i].z + row + generation * 1.2,
                },
            },
            machine = event(name .. "_life"),
        })

        -- the story of this person
        local here, e = villages[i].title, female and "a" or "o"
        local who = "{name} {surname}"
        for state in pairs(states) do
            register.activity(event(name .. "_life"), state, who .. " " .. doing_in(state, e) .. ".")
        end
        say(name .. "_wounded", who .. " cai ferid" .. e .. " na " .. here .. ".")
        say(name .. "_resisted", who .. " (guarda {guard}) apara o golpe dos saqueadores.")
        for _, office in ipairs(possible) do
            local word = words[office][female and 2 or 1]
            say(name .. "_dies_" .. office,
                who .. ", " .. word .. " da " .. here .. ", morre aos {age} anos.")
            if parent then
                say(name .. "_becomes_" .. office,
                    who .. " ({age} anos) assume como " .. word .. " da " .. here .. ".")
            end
            if office == "soldier" then
                for _, other in ipairs(villages) do
                    if other.name ~= v then
                        say(name .. "_marches_on_" .. other.name,
                            who .. " (ataque {attack}) lidera a marcha contra a " .. other.title .. ".")
                    end
                end
            end
        end

        people[v][#people[v] + 1] = {
            type = name, offices = possible, heir = parent ~= nil,
        }
        realm.people[#realm.people + 1] = name
        if parent then
            for _, office in ipairs(parent.offices) do
                rule(parent.name .. "_" .. office .. "_leaves_" .. name,
                    parent.name .. "_dies_" .. office, name .. "_succeeds_" .. office, name)
            end
        end
        parent = { name = name, code = code, female = female, offices = possible }
    end
end

for i, village in ipairs(villages) do
    for j, family in ipairs(order) do
        line_of(i, family, families[village.name][family], j, 2.4)
    end
end
for i, village in ipairs(villages) do
    local mine = reserves[village.name]
    line_of(i, "farmer", mine.farmer, 6, 2.4)
    line_of(i, "soldier", mine.soldier, 7, 2.4)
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
    tell(v, order, "dusk", "dusk")
    tell(v, order, "dawn", "dawn")
    tell(v, { "farmer", "soldier", "merchant" }, "blizzard", v .. "_frostbite")
    for _, other in ipairs(villages) do
        local w = other.name
        if w ~= v then
            tell(v, { "farmer", "soldier" }, w .. "_loots_" .. v, v .. "_sacked")
            -- the order to march reaches the army through a soldier
            tell(v, { "soldier" }, v .. "_march_on_" .. w, v .. "_march_on_" .. w)
            rule(v .. "_musters_on_" .. w, v .. "_orders_" .. w, v .. "_march_on_" .. w,
                v .. "_soldiers_" .. w)
        end
    end

    -- a child asks whether anyone else would be left in the parent's office,
    -- and whoever holds it answers
    for _, child in ipairs(people[v]) do
        if child.heir then
            for _, office in ipairs(child.offices) do
                for _, holder in ipairs(people[v]) do
                    for _, held in ipairs(holder.offices) do
                        if held == office and holder.type ~= child.type then
                            rule(child.type .. "_asks_" .. holder.type .. "_" .. office,
                                child.type .. "_wants_" .. office,
                                v .. "_who_is_" .. office, holder.type)
                        end
                    end
                end
                rule(v .. "_" .. office .. "_answers_" .. child.type,
                    v .. "_has_" .. office, v .. "_has_" .. office, child.type)
            end
        end
    end

    -- what the people say
    local here = village.title
    say(v .. "_declares_war", "{name} {surname} declara guerra em nome da " .. here .. ".")
    say(v .. "_buys_grain", "{name} {surname} abre a bolsa e compra grãos para a " .. here .. ".")
    say(v .. "_caravan_departs", "{name} {surname} despacha uma caravana da " .. here .. ".")
    say(v .. "_cure", "{name} {surname} trata os doentes da " .. here .. ".")

    -- what the people do to their village
    for _, name in ipairs({ "_guard_up", "_guard_down" }) do
        rule(v .. name .. "_at_the_gate", v .. name, v .. name, v .. "_gate")
    end
    rule(v .. "_fields_stop", v .. "_fields_idle", v .. "_fields_idle", granary)
    rule(v .. "_fields_resume", v .. "_fields_tended", v .. "_fields_tended", granary)
    rule(v .. "_grain_bought", v .. "_buys_grain", v .. "_gets_loot", granary)
    register.rule(event(v .. "_sends_caravan"), {
        on = event(v .. "_caravan_departs"), spawn = event(v .. "_caravan"),
    })
end
