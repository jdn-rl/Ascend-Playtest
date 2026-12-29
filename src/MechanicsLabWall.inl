// The wall the player's double stands in (UpdateLabCopy). The shader cuts out what that car covers.
if (auto camera = gameWrapper->GetCamera(); camera && session.copy.ready) {
    if (const auto view = barrierProjection(canvas, camera)) {
        const auto& match = tutor.attempt().cutout;
        const auto middle = lab::playerSpawn(drill).launchPosition + lab::Cutout::wall;
        // Turns green as the player's car comes round to it, and all the way once it fits.
        const float off = scene != lab::Scene::ready && scene != lab::Scene::moving ? 180.f : match.error(session.frame, rollSide);
        const float fit = match.held > 0.f ? 1.f : std::clamp((40.f - off) / 50.f, 0.f, .5f);
        const auto edge = training::blendColor(palette.accent, good, fit);
        training::GoalBarrierScene arena{};
        arena.cutout = training::SceneCutout{.center = {middle.x, middle.y, middle.z}, .across = {lab::Cutout::wallWidth, 0.f, 0.f},
            .up = {0.f, 0.f, lab::Cutout::wallHeight}, .color = {edge.r, edge.g, edge.b}, .reach = lab::Cutout::reach, .fit = fit};
        arena.view = *view;
        dx11Barrier_.submit(std::move(arena));
        finishSent = true;
    }
}
