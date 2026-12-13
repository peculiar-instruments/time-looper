# Reads midi/midi-map.json (the default CC map, shared with uc4ctl) and writes
# MidiMapData.inc, the C++ table the plugin builds its default map from. The JSON is the
# only copy: edit it, never the generated file. A malformed map stops the configure here;
# capsules/time-looper/MidiMap.h checks the table against the parameter list at compile time.
#
# timelooper_midi_map(<target> <json> <output dir>)
function(timelooper_midi_map target json outdir)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${json}")
    file(READ "${json}" map)

    string(JSON channel ERROR_VARIABLE err GET "${map}" channel)
    if(err OR NOT channel STREQUAL "all")
        message(FATAL_ERROR "${json}: \"channel\" must be \"all\"")
    endif()
    string(JSON message ERROR_VARIABLE err GET "${map}" message)
    if(err OR NOT message STREQUAL "cc")
        message(FATAL_ERROR "${json}: \"message\" must be \"cc\"")
    endif()

    string(JSON count LENGTH "${map}" parameters)
    math(EXPR last "${count} - 1")
    set(lines "")
    set(seen_ids "")
    set(seen_ccs "")
    foreach(i RANGE ${last})
        string(JSON entry GET "${map}" parameters ${i})
        string(JSON id GET "${entry}" id)
        string(JSON kind GET "${entry}" kind)
        string(JSON cc GET "${entry}" cc)
        set(where "${json}: parameters[${i}] (${id})")

        if(NOT kind MATCHES "^(continuous|toggle|trigger|choice)$")
            message(FATAL_ERROR "${where}: unknown kind \"${kind}\"")
        endif()
        if(NOT cc MATCHES "^[0-9]+$" OR cc GREATER 127)
            message(FATAL_ERROR "${where}: cc ${cc} is not 0-127")
        endif()
        if(id IN_LIST seen_ids)
            message(FATAL_ERROR "${where}: id listed twice")
        endif()
        if(cc IN_LIST seen_ccs)
            message(FATAL_ERROR "${where}: cc ${cc} used twice")
        endif()
        list(APPEND seen_ids "${id}")
        list(APPEND seen_ccs "${cc}")

        set(options 0)
        if(kind STREQUAL "choice")
            string(JSON options ERROR_VARIABLE err LENGTH "${entry}" options)
            if(err OR options LESS 2)
                message(FATAL_ERROR "${where}: a choice needs at least two options")
            endif()
        endif()

        string(JSON values ERROR_VARIABLE err GET "${entry}" values)
        if(err)
            set(values "even")
        elseif(NOT values STREQUAL "pedal" OR NOT kind STREQUAL "choice")
            message(FATAL_ERROR "${where}: \"values\" may only be \"pedal\", on a choice")
        endif()

        # What the plugin does, when it differs from the kind uc4ctl lays out (Clock: a
        # choice on the controller, swept continuously so Smooth works; Overdub: a toggle
        # that is on only while the button is held).
        string(JSON reaction ERROR_VARIABLE err GET "${entry}" reaction)
        if(err)
            set(reaction "kind")
        elseif(NOT (reaction STREQUAL "continuous" AND kind STREQUAL "choice") AND NOT (reaction STREQUAL "momentary" AND (kind STREQUAL "toggle" OR kind STREQUAL "trigger")))
            message(FATAL_ERROR "${where}: \"reaction\" may only be \"continuous\" on a choice, or \"momentary\" on a toggle or trigger")
        endif()

        string(JSON tuning ERROR_VARIABLE err GET "${entry}" tuning)
        set(line "    { \"${id}\", ${cc}, MapKind::${kind}, ${options}, MapValues::${values}, MapReaction::${reaction} },\n")
        if(NOT err AND tuning)
            set(line "#if TIMELOOPER_TUNING\n${line}#endif\n")
        endif()
        string(APPEND lines "${line}")
    endforeach()

    file(CONFIGURE OUTPUT "${outdir}/MidiMapData.inc"
        CONTENT "// Generated from midi/midi-map.json by midi/MidiMap.cmake. Do not edit.\n@lines@"
        @ONLY)
    target_include_directories(${target} INTERFACE "${outdir}")
endfunction()
