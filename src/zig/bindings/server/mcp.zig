//! Zig bindings for src/server/lschat_server/mcp/mcp.h.
//! Contract owner: voiceassistant src/server/lschat_server/mcp.

const c = @cImport({
    @cInclude("stdint.h");
    @cInclude("stddef.h");
    @cInclude("cJSON.h");
    @cInclude("mcp.h");
});

pub const c_api = c;

pub const CJson = c.cJSON;
pub const Tool = c.struct_mcp_tool;
pub const ListCallback = ?*const fn ([*c]const u8) callconv(.C) ?*CJson;
pub const CallCallback = ?*const fn ([*c]const u8, [*c]const u8, ?*CJson) callconv(.C) ?*CJson;

pub const addTool = c.mcp_tool_add;
pub const removeTool = c.mcp_tool_remove;
pub const respondCallResult = c.mcp_tool_call_result_response;
pub const listInfoCreateDefault = c.mcp_tool_list_info_create_default;
pub const infoPropertiesGet = c.mcp_tool_info_properties_get;
pub const infoRequiredGet = c.mcp_tool_info_required_get;
pub const infoAddProperty = c.mcp_tool_info_add_property;
pub const infoAddJsonProperty = c.mcp_tool_info_add_json_property;
pub const callResultCreate = c.mcp_tool_call_result_create;
pub const callArgsGet = c.mcp_tool_call_args_get;
pub const process = c.mcp_process;
pub const init = c.mcp_init;

pub const json = struct {
    pub const isTrue = c.cJSON_IsTrue;
    pub const isBool = c.cJSON_IsBool;
    pub const isNumber = c.cJSON_IsNumber;
    pub const isString = c.cJSON_IsString;
    pub const isArray = c.cJSON_IsArray;
    pub const parse = c.cJSON_Parse;
    pub const createArray = c.cJSON_CreateArray;
    pub const createObject = c.cJSON_CreateObject;
    pub const createString = c.cJSON_CreateString;
    pub const delete = c.cJSON_Delete;
    pub const getObjectItem = c.cJSON_GetObjectItem;
    pub const getArraySize = c.cJSON_GetArraySize;
    pub const getArrayItem = c.cJSON_GetArrayItem;
    pub const addItemToArray = c.cJSON_AddItemToArray;
    pub const addItemToObject = c.cJSON_AddItemToObject;
    pub const addStringToObject = c.cJSON_AddStringToObject;
    pub const addBoolToObject = c.cJSON_AddBoolToObject;
};

pub inline fn mutableNamePtr(name: [:0]const u8) [*c]u8 {
    return @ptrCast(@constCast(name.ptr));
}

pub inline fn constPtr(text: [:0]const u8) [*c]const u8 {
    return @ptrCast(text.ptr);
}
