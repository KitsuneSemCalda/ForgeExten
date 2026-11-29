-- Everything about the door and its bell lives here. C++ only provides the
-- behaviors.

register.component("base:rotation", { angle = 0 })
-- angles in degrees, speed in degrees per second
register.component("base:swing", { closed = 0, open = 90, speed = 180 })
register.component("base:clapper", { position = 0, struck = 1, rest = 0, speed = 4 })

local swing = behavior.move { value = "rotation.angle", to = "swing.open", speed = "swing.speed" }
local swing_back = behavior.move { value = "rotation.angle", to = "swing.closed", speed = "swing.speed" }

-- interact moves or reverses the door; a lock holds it where it is. A state
-- emits every time it is entered, so arriving ("opened", "shut") and resting
-- after an unlock ("open", "closed") are different states.
local function at_open(emit)
    return { emit = emit, on = { ["base:interact"] = "closing", ["base:lock"] = "locked_open" } }
end
local function at_closed(emit)
    return { emit = emit, on = { ["base:interact"] = "opening", ["base:lock"] = "locked_closed" } }
end

register.machine("base:swing_door", {
    with = { rotation = "base:rotation", swing = "base:swing" },
    initial = "closed",
    states = {
        closed = at_closed(),
        opening = { run = swing, done = "opened", on = { ["base:interact"] = "closing", ["base:lock"] = "locked_opening" } },
        opened = at_open("base:opened"),
        open = at_open(),
        closing = { run = swing_back, done = "shut", on = { ["base:interact"] = "opening", ["base:lock"] = "locked_closing" } },
        shut = at_closed("base:closed"),
        locked_closed = { on = { ["base:unlock"] = "closed" } },
        locked_opening = { on = { ["base:unlock"] = "opening" } },
        locked_open = { on = { ["base:unlock"] = "open" } },
        locked_closing = { on = { ["base:unlock"] = "closing" } },
    },
})

register.machine("base:ringing_bell", {
    with = { clapper = "base:clapper" },
    initial = "quiet",
    states = {
        quiet = { on = { ["base:ring"] = "striking" } },
        striking = {
            run = behavior.move { value = "clapper.position", to = "clapper.struck", speed = "clapper.speed" },
            done = "returning",
        },
        returning = {
            emit = "base:rang",
            run = behavior.move { value = "clapper.position", to = "clapper.rest", speed = "clapper.speed" },
            done = "quiet",
        },
    },
})

register.entity("base:door", {
    components = { ["base:rotation"] = {}, ["base:swing"] = {} },
    machine = "base:swing_door",
})
register.entity("base:bell", {
    components = { ["base:clapper"] = {} },
    machine = "base:ringing_bell",
})

-- the door only says that it opened; the world decides that bells ring
register.rule("base:opening_rings", { on = "base:opened", send = "base:ring", to = "base:bell" })

register.scene("base:demo", {
    ticks = 200,
    entities = {
        { name = "front", type = "base:door" },
        { name = "back", type = "base:door" },
        { name = "bell", type = "base:bell" },
    },
    -- without a target, an event reaches every entity whose state accepts it
    events = {
        { tick = 0, name = "base:interact", target = "front" },
        { tick = 60, name = "base:interact" },
        { tick = 70, name = "base:lock", target = "front" },
        { tick = 130, name = "base:interact", target = "front" }, -- ignored: locked
        { tick = 140, name = "base:unlock" },
    },
})
