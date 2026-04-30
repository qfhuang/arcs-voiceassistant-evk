/* Application custom linker sections */

    /* MCP tool registry */
    .mcp_tool : ALIGN(4) {
        . = ALIGN(4);
        __mcp_tool_start = .;
        KEEP(*(.mcp_tool))
        . = ALIGN(4);
        __mcp_tool_end = .;
    } >ROM AT>ROM
