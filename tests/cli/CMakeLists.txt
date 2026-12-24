on_add_test(test_cli test_cli.cpp test_mcp_http.cpp LIBS ournotes_cli)
# (the guide built in is all of docs/agents.md)
target_compile_definitions(test_cli PRIVATE OURNOTES_AGENT_GUIDE_FILE="${PROJECT_SOURCE_DIR}/docs/agents.md")
