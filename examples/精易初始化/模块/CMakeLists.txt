easy_add_source_module(startup PROJECT "精易初始化.eproj" OUTPUT_NAME "精易初始化")
easy_add_module(startup_ec PROJECT "精易初始化.eproj" OUTPUT_NAME "精易初始化")
set_target_properties(startup_ec PROPERTIES EXCLUDE_FROM_ALL TRUE)
