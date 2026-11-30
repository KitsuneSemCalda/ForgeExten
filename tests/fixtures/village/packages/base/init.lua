-- A village that keeps going by itself. The scene sends no event: the sun is
-- the clock, and everything else answers what others announce.

-- move() over this component works as a stopwatch: up from empty to full, or
-- back. rate is per second, so rate = 2 lasts half a second.
register.component("base:timer", { value = 0, empty = 0, full = 1, rate = 2 })

local fill = behavior.move { value = "timer.value", to = "timer.full", speed = "timer.rate" }
local drain = behavior.move { value = "timer.value", to = "timer.empty", speed = "timer.rate" }
local timer = { timer = "base:timer" }

register.machine("base:sky", {
    with = timer,
    initial = "night",
    states = {
        night = { emit = "base:sunset", run = fill, done = "day" },
        day = { emit = "base:sunrise", run = drain, done = "night" },
    },
})

register.machine("base:rooster_life", {
    with = timer,
    initial = "asleep",
    states = {
        asleep = { on = { ["base:see_light"] = "crowing" } },
        crowing = { emit = "base:crow", run = fill, done = "settling" },
        settling = { run = drain, done = "asleep" },
    },
})

-- the baker works in batches until the sun sets
register.machine("base:baker_life", {
    with = timer,
    initial = "sleeping",
    states = {
        sleeping = { on = { ["base:wake"] = "kneading" } },
        kneading = { run = fill, done = "shaping", on = { ["base:rest"] = "sleeping" } },
        shaping = { run = drain, done = "waiting", on = { ["base:rest"] = "sleeping" } },
        waiting = {
            emit = "base:dough",
            on = { ["base:collect"] = "kneading", ["base:rest"] = "sleeping" },
        },
    },
})

register.machine("base:oven_work", {
    with = timer,
    initial = "empty",
    states = {
        empty = { on = { ["base:bake"] = "baking" } },
        baking = { run = fill, done = "ready" },
        ready = { emit = "base:bread", run = drain, done = "empty" },
    },
})

register.machine("base:lamp_switch", {
    initial = "lit",
    states = {
        lit = { emit = "base:lamp_lit", on = { ["base:put_out"] = "dark" } },
        dark = { emit = "base:lamp_out", on = { ["base:light"] = "lit" } },
    },
})

-- a day and a night last a bit over three seconds each. The sunset must not
-- fall on the tick a batch is ready, or the order of the two events would
-- decide whether the baker still collects it.
register.entity("base:sun", {
    components = { ["base:timer"] = { rate = 0.3 } },
    machine = "base:sky",
})
register.entity("base:rooster", { components = { ["base:timer"] = {} }, machine = "base:rooster_life" })
register.entity("base:baker", { components = { ["base:timer"] = {} }, machine = "base:baker_life" })
register.entity("base:oven", { components = { ["base:timer"] = {} }, machine = "base:oven_work" })
register.entity("base:lamp", { components = {}, machine = "base:lamp_switch" })

-- how the world connects them: nobody here knows who is listening
register.rule("base:light_reaches_rooster", { on = "base:sunrise", send = "base:see_light", to = "base:rooster" })
register.rule("base:crow_wakes_baker", { on = "base:crow", send = "base:wake", to = "base:baker" })
register.rule("base:dough_goes_in", { on = "base:dough", send = "base:bake", to = "base:oven" })
register.rule("base:bread_comes_out", { on = "base:bread", send = "base:collect", to = "base:baker" })
register.rule("base:night_stops_work", { on = "base:sunset", send = "base:rest", to = "base:baker" })
register.rule("base:day_puts_lamps_out", { on = "base:sunrise", send = "base:put_out", to = "base:lamp" })
register.rule("base:night_lights_lamps", { on = "base:sunset", send = "base:light", to = "base:lamp" })

register.scene("base:village", {
    entities = {
        { name = "sun", type = "base:sun" },
        { name = "rooster", type = "base:rooster" },
        { name = "baker", type = "base:baker" },
        { name = "oven", type = "base:oven" },
        { name = "square_lamp", type = "base:lamp" },
        { name = "gate_lamp", type = "base:lamp" },
    },
})
