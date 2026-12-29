# Copies what the Ascend app draws with, and the licenses that go with it.
file(MAKE_DIRECTORY "${TO}")
foreach(file AscendAccent.png BetterTrainingCustomTraining.png BetterTrainingOffence.png BetterTrainingSettings.png BetterTrainingLeftStick.png
        BetterTrainingRightStick.png BarlowSemiCondensed-Bold.ttf BarlowSemiCondensed-SemiBold.ttf Barlow-OFL.txt Kenney-CC0.txt Lucide-LICENSE.txt
        BootstrapIcons-LICENSE.txt BetterTrainingRanks ControllerDpad KenneyPlayStation)
    if(NOT EXISTS "${FROM}/${file}")
        message(FATAL_ERROR "${file} is missing from assets.")
    endif()
    file(COPY "${FROM}/${file}" DESTINATION "${TO}")
endforeach()
