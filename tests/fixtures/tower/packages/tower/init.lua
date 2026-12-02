-- Two floors and a player that climbs with E, one process for each floor:
--   ForgeExten serve --zone tower:ground --link-key k --link-port 7877 \
--     --peer tower:upper=127.0.0.1:7878,127.0.0.1:7778 tests/fixtures/tower/packages
--   ForgeExten serve --zone tower:upper --port 7778 --link-key k --link-port 7878 \
--     --peer tower:ground=127.0.0.1:7877,127.0.0.1:7777 tests/fixtures/tower/packages

register.component("tower:walk", { speed = 4, forward = 1 })
register.machine("tower:walker", {
    with = { pos = "engine:position", walk = "tower:walk" },
    initial = "idle",
    states = {
        idle = { on = { ["tower:w_down"] = "forward", ["tower:e_down"] = "climbing" } },
        forward = {
            run = behavior.step { value = "pos.z", by = "walk.forward", speed = "walk.speed" },
            on = { ["tower:w_up"] = "idle", ["tower:e_down"] = "climbing" },
        },
        climbing = { emit = "tower:go_up", on = { ["tower:arrived"] = "idle" } },
    },
})
register.entity("tower:walker", { components = { ["engine:position"] = {}, ["tower:walk"] = {} }, machine = "tower:walker" })
register.machine("tower:still", { initial = "a", states = { a = {} } })
register.entity("tower:rock", { components = { ["engine:position"] = {} }, machine = "tower:still" })
register.controls("tower:keys", { entity = "tower:walker", keys = {
    w = { down = "tower:w_down", up = "tower:w_up" }, e = { down = "tower:e_down" } } })
register.scene("tower:ground", { entities = { { name = "ground_rock", type = "tower:rock" } } })
register.scene("tower:upper", { entities = {
    { name = "upper_rock", type = "tower:rock" }, { name = "upper_rock2", type = "tower:rock" } } })
register.zone("tower:ground", { scene = "tower:ground", neighbors = { "tower:upper" },
    exits = { ["tower:go_up"] = "tower:upper" } })
register.zone("tower:upper", { scene = "tower:upper", neighbors = { "tower:ground" }, arrive = "tower:arrived" })
