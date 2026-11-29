-- Everything about the door lives here. C++ only provides the behaviors.

register.component("base:rotation", { angle = 0 })
-- angles in degrees, speed in degrees per second
register.component("base:swing", { closed = 0, open = 90, speed = 180, opening = false, moving = false })
register.component("base:lock", {})

register.entity("base:door", {
    components = { ["base:rotation"] = {}, ["base:swing"] = {} },
})

register.system("base:swing_interact", {
    on = "base:interact",
    with = { swing = "base:swing" },
    without = { "base:lock" },
    run = behavior.toggle { field = "swing.opening", activate = "swing.moving" },
})

register.system("base:lock_swing", {
    on = "base:lock",
    with = { swing = "base:swing" },
    run = behavior.add("base:lock"),
})

register.system("base:unlock_swing", {
    on = "base:unlock",
    with = { swing = "base:swing" },
    run = behavior.remove("base:lock"),
})

register.system("base:swing_motion", {
    with = { swing = "base:swing", rotation = "base:rotation" },
    without = { "base:lock" },
    run = behavior.swing {
        value = "rotation.angle",
        closed = "swing.closed",
        open = "swing.open",
        speed = "swing.speed",
        opening = "swing.opening",
        moving = "swing.moving",
        opened_event = "base:opened",
        closed_event = "base:closed",
    },
})

register.scene("base:demo", {
    ticks = 200,
    entities = {
        { name = "front", type = "base:door" },
        { name = "back", type = "base:door" },
    },
    -- without a target, an event reaches every entity a system accepts
    events = {
        { tick = 0, name = "base:interact", target = "front" },
        { tick = 60, name = "base:interact" },
        { tick = 70, name = "base:lock", target = "front" },
        { tick = 130, name = "base:interact", target = "front" }, -- ignored: locked
        { tick = 140, name = "base:unlock" },
    },
})
