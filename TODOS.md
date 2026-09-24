# Refactor TODOs

## Start with this

* Explore my automatic C++ forwarding idea:
1. Maintain a stable C api where applicable
2. Automatically generate C++ headers forwarding into the C

## Directories, Include, Naming, Core
* Move internal headers out of the public include directory
* Move into subdirectories (core, utils, debug, etc.)
* Cleanup backend interface pattern uniformly - Rainfall owns the heart of our PAL
* Prefer snake_case rf_subsystem_procname() for C api
* Drop C++ specific headers (except for our actual C++ interfaces) - explained below

## Logging

* Refer to [Section 1](#directories-include-naming-core)
* Cleanup to modern C++ internally, allow the host to set the log function

## Dolphin SDK shims (misc.)

* Drop the catch-all dolphin_pc and os_pc
* Refactor some of the API surface to properly match the OG again (E.g. OSMessageQueue)
* Write basic tests (where applicable)

## Audio
* Refer to [Section 1](#directories-include-naming-core)
* Write basic tests (where applicable)
* Centralize API surface for the public include directory
* Combine sdl_device.cpp & audio_pc.cpp into sdl.cpp

## Input, Movie, Module, CARD

* Refer to [Section 1](#directories-include-naming-core)
* Write basic tests (where applicable)

## Renderer

* Refer to [Section 1](#directories-include-naming-core)
* Write basic tests (where applicable)
* Cleanup the port-facing API surface

## CMake

* Create clean functions and ensure the architecture is uniform across subsystems
* Drop complexity however possible - CI can vendor pre-compiled dynamic libs for things like Shadercross
* Cleanup platform-specific behavior as much as possible (Refer to [section 1](#directories-include-naming-core))

## Following Pass

* Documentation (Ideally - this should be done at every step of this overhaul)
* Avoid versioning drift (1 file or spot determines the version throughout the project)
* Review, review, review
