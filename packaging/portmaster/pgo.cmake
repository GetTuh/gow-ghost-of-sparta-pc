# Profile-guided optimization for the PortMaster build: build_in_container.sh
# includes this after project(Sparta) with PORTMASTER_PGO_FLAGS set, for
# scripts/build_portmaster.sh --pgo-generate and --pgo-use.
if(PORTMASTER_PGO_FLAGS)
    separate_arguments(portmaster_pgo_flags UNIX_COMMAND "${PORTMASTER_PGO_FLAGS}")
    add_compile_options(${portmaster_pgo_flags})
    add_link_options(${portmaster_pgo_flags})
endif()
