-- One role for each village: its chair. What the player is told, sees and is
-- asked, and the rules that carry the orders out.

local villages, event, rule, title = realm.villages, realm.event, realm.rule, realm.title
local people, tell = realm.members, realm.tell_office

local function others(v)
    local result = {}
    for _, other in ipairs(villages) do
        if other.name ~= v then
            result[#result + 1] = other.name
        end
    end
    return result
end

-- the envoys between two villages, named in the order the villages are
local function envoys(v, w)
    for _, village in ipairs(villages) do
        if village.name == v then
            return v .. "_" .. w
        elseif village.name == w then
            return w .. "_" .. v
        end
    end
end

local function say(name, text)
    register.message(event(name), text)
end

for _, village in ipairs(villages) do
    local v, here = village.name, village.title
    local granary = v .. "_granary"

    -- the councils hear what happens and bring it to the chair
    for _, name in ipairs({ "_hungry", "_surplus" }) do
        rule(v .. "_larder" .. name, v .. name, v .. name, v .. "_larder")
    end
    tell(v, { "soldier" }, v .. "_starving", v .. "_starving")
    tell(v, { "soldier" }, v .. "_fed", v .. "_fed")
    for _, name in ipairs({ "_still_starving", "_still_fed" }) do
        tell(v, { "soldier" }, v .. name, v .. name)
        say(v .. name, "")
    end
    say(v .. "_starving", "A fome enfraquece a tropa da " .. here .. ".")
    say(v .. "_fed", "A tropa da " .. here .. " recupera as forças.")
    rule(v .. "_matter_of_surplus", v .. "_surplus", v .. "_surplus", v .. "_surplus_matter")
    rule(v .. "_matter_of_hunger", v .. "_hungry", v .. "_hungry", v .. "_hunger_matter")
    rule(v .. "_matter_of_sick", v .. "_someone_sick", v .. "_someone_sick", v .. "_sick_matter")
    tell(v, { "noble" }, v .. "_counsel_hunger", v .. "_counsel_hunger")
    tell(v, { "noble" }, v .. "_counsel_sick", v .. "_counsel_sick")
    for _, trade in ipairs({ "soldier", "farmer", "merchant" }) do
        tell(v, { trade }, v .. "_cure_" .. trade, v .. "_cure_" .. trade)
        say(v .. "_cure_" .. trade, "")
    end
    tell(v, { "noble" }, v .. "_council_time", v .. "_council_time")
    tell(v, { "noble" }, v .. "_counsel_surplus", v .. "_counsel_surplus")
    tell(v, { "noble" }, v .. "_family_time", v .. "_family_time")
    -- what is ordered reaches who does it
    tell(v, { "farmer" }, v .. "_calls_toil", v .. "_calls_toil")
    tell(v, { "soldier" }, v .. "_calls_wall", v .. "_calls_wall")
    tell(v, { "soldier" }, v .. "_calls_train", v .. "_calls_train")
    tell(v, { "farmer", "merchant" }, v .. "_levies", v .. "_taxed")
    rule(v .. "_toil_reaches_granary", v .. "_harvest_in", v .. "_gets_loot", granary)
    for _, w in ipairs(others(v)) do
        rule(v .. "_matter_of_" .. w, w .. "_loots_" .. v, v .. "_looted_by_" .. w,
            v .. "_grudge_matter_" .. w)
        tell(v, { "noble" }, v .. "_wronged_by_" .. w, v .. "_wronged_by_" .. w)
        for _, order in ipairs({ "_declares_war_on_", "_offers_peace_" }) do
            rule(v .. order .. w .. "_at_the_envoys", v .. order .. w, v .. order .. w,
                envoys(v, w) .. "_envoys")
        end
        say(v .. "_declares_war_on_" .. w,
            "{name} {surname} declara guerra à " .. title(w) .. ".")
        say(v .. "_offers_peace_" .. w,
            "{name} {surname} manda presentes à " .. title(w) .. " e pede paz.")
        say(v .. "_asks_revenge_" .. w, "")
        say(v .. "_wronged_by_" .. w, "")
    end
    say(v .. "_calls_wall", "{name} {surname} manda reforçar a muralha.")
    say(v .. "_calls_train", "{name} {surname} manda treinar para o ataque.")
    say(v .. "_calls_toil", "{name} {surname} convoca um mutirão nos campos.")
    say(v .. "_levies", "{name} {surname} cobra tributo da " .. here .. ".")
    say(v .. "_harvest_in", "O mutirão enche os cestos da " .. here .. ".")
    for _, name in ipairs({ "_council_time", "_counsel_surplus", "_family_time", "_asks_council",
        "_asks_hunger_rich", "_asks_hunger_poor", "_asks_surplus", "_asks_healer",
        "_counsel_hunger", "_counsel_sick" }) do
        say(v .. name, "")
    end
end

for _, village in ipairs(villages) do
    local v, here = village.name, village.title
    local set, news, choices = {}, {}, {}
    local watch = { event(v .. "_granary") }
    local function told(name)
        news[#news + 1] = event(name)
    end
    local function option(text, send)
        return { text = text, send = event(send) }
    end
    local function ask(on, text, options)
        choices[#choices + 1] = { on = event(on), text = text, options = options }
    end
    local function chair(type)
        set[event(type)] = { ["base:seat"] = { ruled = 1 } }
    end

    for _, name in ipairs({ "_council", "_family_council", "_surplus_matter", "_hunger_matter",
        "_sick_matter", "_larder" }) do
        chair(v .. name)
    end
    for _, w in ipairs(others(v)) do
        chair(v .. "_grudge_matter_" .. w)
    end
    for _, name in ipairs({ "_surplus", "_hungry", "_buys_grain", "_calls_wall", "_calls_train",
        "_calls_toil", "_levies", "_harvest_in", "_cure", "_starving", "_fed" }) do
        told(v .. name)
    end
    local war, peace = {}, {}
    for _, w in ipairs(others(v)) do
        local pair = envoys(v, w)
        watch[#watch + 1] = event(v .. "_soldiers_" .. w)
        set[event(pair .. "_envoys")] = set[event(pair .. "_envoys")]
            or { ["base:pact"] = { [v .. "_ruled"] = 1 } }
        told(v .. "_declares_war_on_" .. w)
        told(v .. "_offers_peace_" .. w)
        told(w .. "_declares_war")
        told(v .. "_loots_" .. w)
        told(w .. "_loots_" .. v)
        told(v .. "_repels_" .. w)
        told(w .. "_repels_" .. v)
        told(v .. "_charms_" .. w)
        told(w .. "_charms_" .. v)
        told(w .. "_swears_revenge_on_" .. v)
        told(v .. "_army_" .. w .. "_home")
        told(w .. "_army_" .. v .. "_left")
        told(pair .. "_truce")
        war[#war + 1] = option("Declarar guerra à " .. title(w), v .. "_order_war_" .. w)
        peace[#peace + 1] = option("Pedir paz à " .. title(w) .. " (custa a bolsa)",
            v .. "_order_peace_" .. w)
    end
    for _, w in ipairs(others(v)) do
        watch[#watch + 1] = event(envoys(v, w) .. "_envoys")
    end
    for i, other in ipairs(villages) do
        local next_village = villages[i % #villages + 1]
        if other.name == v or next_village.name == v then
            told(other.name .. "_caravan_reaches_" .. next_village.name)
        end
    end
    told("first_snow")
    told("blizzard")

    local nothing = option("Não fazer nada", v .. "_order_nothing")
    local tax = option("Cobrar tributo (enche a bolsa, esvazia a dos outros)", v .. "_order_tax")
    ask(v .. "_asks_council", "Conselho. A bolsa tem {money} moedas. O que ordena?", {
        war[1], war[2], peace[1], peace[2],
        option("Reforçar a muralha (a fome não a abala)", v .. "_order_wall"),
        option("Treinar para o ataque (a fome não o abala)", v .. "_order_train"),
        option("Mutirão nos campos (mais comida, gente exausta)", v .. "_order_toil"),
        tax, nothing,
    })
    ask(v .. "_asks_hunger_rich", "A " .. here .. " passa fome. Há {money} moedas.", {
        option("Comprar grãos", v .. "_order_grain"), war[1], war[2], nothing,
    })
    ask(v .. "_asks_hunger_poor", "A " .. here .. " passa fome e a bolsa tem só {money} moedas.", {
        tax, war[1], war[2], nothing,
    })
    ask(v .. "_asks_surplus", "O celeiro está cheio. O que fazer com a fartura?", {
        option("Despachar uma caravana (alimenta a vizinha)", v .. "_order_caravan"),
        tax, option("Guardar", v .. "_order_nothing"),
    })
    ask(v .. "_asks_healer", "Há doentes na " .. here .. ". Quem é tratado primeiro?", {
        option("A tropa", v .. "_heal_soldier"),
        option("Quem planta", v .. "_heal_farmer"),
        option("Quem negocia", v .. "_heal_merchant"),
        option("Quem cura decide", v .. "_order_nothing"),
    })
    for _, w in ipairs(others(v)) do
        ask(v .. "_asks_revenge_" .. w,
            "A " .. title(w) .. " saqueou a " .. here .. ". O que ordena?", {
            option("Revidar", v .. "_order_war_" .. w),
            option("Pedir paz (custa a bolsa)", v .. "_order_peace_" .. w),
            option("Aguentar", v .. "_order_nothing"),
        })
    end

    for _, someone in ipairs(people[v]) do
        local id = someone.type
        chair(id)
        -- the board shows the family that holds the chair
        if someone.offices[1] == "noble" then
            watch[#watch + 1] = event(id)
        end
        told(id .. "_wounded")
        told(id .. "_masters")
        for _, office in ipairs(someone.offices) do
            told(id .. "_dies_" .. office)
            if someone.heir then
                told(id .. "_becomes_" .. office)
            end
            if office == "noble" then
                told(id .. "_abdicates")
            end
        end
        if someone.heir and someone.offices[1] == "noble" then
            ask(id .. "_asks_study",
                "{name} {surname} ({age} anos, sabe {level%}% do ofício) pergunta o que aprender.", {
                option("Governo (aprende o dobro)", id .. "_study_hard"),
                option("Armas (luta melhor, aprende a metade)", id .. "_study_arms"),
                option("Que assuma agora: abdicar", v .. "_abdicate"),
            })
        end
    end

    register.role(event("rule_" .. v), {
        title = "A nobreza da " .. here,
        set = set,
        news = news,
        watch = watch,
        choices = choices,
    })
end

for _, village in ipairs(villages) do
    for _, someone in ipairs(people[village.name]) do
        local id = someone.type
        local noble = false
        for _, office in ipairs(someone.offices) do
            noble = noble or office == "noble"
        end
        if noble then
            say(id .. "_abdicates", "{name} {surname} abdica e se retira.")
        end
        if someone.heir and someone.offices[1] == "noble" then
            say(id .. "_asks_study", "")
        end
    end
end
