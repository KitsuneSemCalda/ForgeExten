-- A walker that a player moves with W, and a rock. Used to try the server and
-- the client (`ForgeExten serve`, `ForgeExten join`).
register.component("arena:walk", { speed = 4, forward = 1 })
register.machine("arena:walker", {
    with = { pos = "engine:position", walk = "arena:walk" },
    initial = "idle",
    states = {
        idle = { on = { ["arena:w_down"] = "forward" } },
        forward = {
            run = behavior.step { value = "pos.z", by = "walk.forward", speed = "walk.speed" },
            on = { ["arena:w_up"] = "idle" },
        },
    },
})
register.entity("arena:walker", {
    components = { ["engine:position"] = {}, ["arena:walk"] = {} },
    machine = "arena:walker",
})
register.machine("arena:still", { initial = "a", states = { a = {} } })
register.entity("arena:rock", { components = { ["engine:position"] = {} }, machine = "arena:still" })
register.controls("arena:keys", {
    entity = "arena:walker",
    keys = { w = { down = "arena:w_down", up = "arena:w_up" } },
})
register.camera("arena:camera", { follow = "arena:walker", range = 20 })
register.scene("arena:field", { entities = {
    { name = "rock", type = "arena:rock", values = { ["engine:position"] = { x = 3, z = 5 } } },
} })
