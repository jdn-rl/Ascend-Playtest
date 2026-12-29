// Shared world pass for Rings and Mechanics Lab. Called inside AscendTraining::Draw.
const auto ringInk = ringColor_.followMenu ? palette.accent
    : training::UiColor{ringColor_.r / 255.f, ringColor_.g / 255.f, ringColor_.b / 255.f};
const auto drawRingCourse = [&](const auto& course, int finishNumber, bool bullseyes,
                                const std::optional<training::rings::GhostSample>& ghost) {
    namespace rings = training::rings;
    constexpr training::UiColor ghostInk{.62f, .9f, 1.f};
    const float scale = hudScreen.scale;
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    bool submitted = false;
    if (auto camera = gameWrapper->GetCamera(); camera && !course.empty()) {
        const auto pov = camera.GetPOV();
        const auto forward = RotateVectorWithQuat({1.f, 0.f, 0.f}, RotatorToQuat(pov.rotation));
        const rings::Vec eye{pov.location.X, pov.location.Y, pov.location.Z};
        const rings::Vec look{forward.X, forward.Y, forward.Z};
        const auto depth = [&](rings::Vec p) { return rings::dot(p - eye, look); };
        const auto at = [&](rings::Vec p) { return canvas.ProjectF(Vector{p.x, p.y, p.z}); };
        using Screen = decltype(canvas.ProjectF(Vector{}));
        const auto mix = [](training::UiColor a, training::UiColor b, float t) {
            return training::UiColor{a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
        };
        const auto array = [](rings::Vec p) { return std::array{p.x, p.y, p.z}; };
        const training::UiColor white{1.f, 1.f, 1.f};
        const auto view = barrierProjection(canvas, camera);
        // The Canvas draws over the game's HUD and menus, so while paused only the in-scene rings are drawn.
        const bool useCanvas = !barrierPaused && (!view || !dx11Barrier_.isReady());
        const int shown = std::min<int>(static_cast<int>(course.size()), rings::Session::lookahead);
        training::GoalBarrierScene scene{};
        scene.rings.reserve(static_cast<std::size_t>(shown));
        // Far rings first, so the next ring draws over them.
        for (int offset = shown - 1; offset >= 0; --offset) {
            const auto& ring = course[static_cast<std::size_t>(offset)];
            const bool next = offset == 0;
            const auto u = rings::unit(rings::cross(ring.normal, std::abs(ring.normal.z) < .95f ? rings::Vec{0.f, 0.f, 1.f} : rings::Vec{1.f, 0.f, 0.f}));
            const auto v = rings::cross(ring.normal, u);
            const float r = ring.radius;
            // The next ring takes the Ring Color; the rest are white with a trace of it, as in the game. A race's last
            // ring is yellow from the moment it comes into view.
            const bool finish = ring.number == finishNumber;
            const auto base = finish ? training::UiColor{1.f, .85f, .05f} : next ? ringInk : mix(white, ringInk, .08f);
            auto& shape = scene.rings.emplace_back();
            shape.center = array(ring.center);
            shape.u = array(u * r);
            shape.v = array(v * r);
            shape.color = {base.r, base.g, base.b};
            shape.strength = rings::fadeAhead(offset);
            shape.layers = rings::ringLayers(next, seconds, bullseyes);
            rings::Vec control{}, end{};
            if (offset + 1 < shown) {
                end = course[static_cast<std::size_t>(offset + 1)].center;
                control = ring.center + ring.normal * (rings::length(end - ring.center) * .45f);
                shape.trail = true;
                shape.control = array(control);
                shape.end = array(end);
                shape.trailStrength = rings::fadeAhead(offset + 1);
            }
            if (!useCanvas) continue;

            // The Canvas fills solid whatever the alpha, so it only draws the tube, its core and one thin trail line.
            if (depth(ring.center) + r < 40.f) continue;
            constexpr int sides = 48;
            const auto rim = [&](int i, float share) -> std::optional<Screen> {
                const float angle = 6.2831853f * i / sides;
                const auto p = ring.center + u * (std::cos(angle) * r * share) + v * (std::sin(angle) * r * share);
                if (depth(p) < 40.f) return std::nullopt;
                return at(p);
            };
            const auto band = [&](float inner, float outer, training::UiColor c) {
                const auto ink = canvasColor(c);
                auto in0 = rim(0, inner), out0 = rim(0, outer);
                for (int i = 1; i <= sides; ++i) {
                    const auto in1 = rim(i, inner), out1 = rim(i, outer);
                    if (in0 && out0 && in1 && out1) {
                        canvas.FillTriangle(*in0, *out0, *out1, ink);
                        canvas.FillTriangle(*in0, *out1, *in1, ink);
                    }
                    in0 = in1;
                    out0 = out1;
                }
            };
            band(.935f, .99f, base);
            band(.95f, .975f, mix(base, white, .6f));
            if (next && bullseyes) band(rings::bullseyeShare - .004f, rings::bullseyeShare + .004f, base);
            if (shape.trail) {
                const auto bezier = [&](float t) {
                    return ring.center * ((1.f - t) * (1.f - t)) + control * (2.f * (1.f - t) * t) + end * (t * t);
                };
                canvas.SetColor(canvasColor(white));
                for (int i = 3; i < 21; ++i) {
                    const auto a = bezier(i / 24.f), b = bezier((i + 1) / 24.f);
                    if (depth(a) > 40.f && depth(b) > 40.f) canvas.DrawLine(at(a), at(b), scale);
                }
            }
        }
        if (ghost) {
            auto own = gameWrapper->GetLocalCar();
            const auto spot = own ? own.GetLocation() : pov.location;
            const float strength = rings::ghostStrength(ghost->position, {spot.X, spot.Y, spot.Z}, eye);
            // Thinner far off, where lines this wide would run together.
            const float thick = std::clamp(1800.f / std::max(1.f, rings::length(ghost->position - eye)), .6f, 1.6f);
            if (strength > .02f && useCanvas) { // The Canvas only draws lines, so there it is an outline.
                canvas.SetColor(canvasColor(ghostInk));
                for (const auto& [a, b] : rings::ghostOutline(*ghost)) {
                    scene.lines.push_back({array(a), array(b), {ghostInk.r, ghostInk.g, ghostInk.b}, strength, thick});
                    if (depth(a) > 40.f && depth(b) > 40.f) canvas.DrawLine(at(a), at(b), scale);
                }
            } else if (strength > .02f) {
                // The player's own car seen through, in their team's color.
                std::array<float, 3> paint{.1f, .32f, .82f};
                auto server = gameWrapper->GetGameEventAsServer();
                if (server && own) {
                    auto teams = server.GetTeams();
                    if (const int team = own.GetTeamNum2(); team >= 0 && team < teams.Count()) {
                        const auto color = teams.Get(team).GetPrimaryColor();
                        const float full = std::max({color.R, color.G, color.B}) > 1.5f ? 255.f : 1.f;
                        paint = {color.R / full, color.G / full, color.B / full};
                    }
                }
                constexpr int fennec = 4284;
                for (const auto& part : rings::ghostCar(*ghost, own && own.GetLoadoutBody() == fennec, paint)) {
                    training::SceneSolid solid;
                    solid.center = array(part.center);
                    solid.alpha = .5f * strength;
                    for (const auto& face : part.faces)
                        for (const auto& corner : face.at)
                            solid.triangles.push_back({array(corner), array(face.normal), part.color, 4.f});
                    scene.solids.push_back(std::move(solid));
                }
            }
        }
        if (view) {
            scene.view = *view;
            dx11Barrier_.submit(std::move(scene));
            submitted = true;
        }
    }
    return submitted;
};
