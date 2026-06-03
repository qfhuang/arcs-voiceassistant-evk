//! Project-level helpers for building MCP Zig tools.
//! Keep reusable MCP JSON/result glue here so apps do not duplicate it.

const std = @import("std");
const mcp = @import("../bindings/server/mcp.zig");

pub const type_boolean: [:0]const u8 = "boolean";
pub const type_integer: [:0]const u8 = "integer";
pub const type_string: [:0]const u8 = "string";
pub const type_array: [:0]const u8 = "array";
pub const type_object: [:0]const u8 = "object";

pub const field_content: [:0]const u8 = "content";
pub const field_data: [:0]const u8 = "data";
pub const field_description: [:0]const u8 = "description";
pub const field_enum: [:0]const u8 = "enum";
pub const field_is_error: [:0]const u8 = "isError";
pub const field_items: [:0]const u8 = "items";
pub const field_mime_type: [:0]const u8 = "mimeType";
pub const field_properties: [:0]const u8 = "properties";
pub const field_required: [:0]const u8 = "required";
pub const field_text: [:0]const u8 = "text";
pub const field_type: [:0]const u8 = "type";

pub const result_image_type: [:0]const u8 = "image";
pub const result_text_type: [:0]const u8 = "text";
pub const image_mime_type_url: [:0]const u8 = "url";
pub const completed_text: [:0]const u8 = "\xe5\xb7\xb2\xe5\xae\x8c\xe6\x88\x90\xe6\x93\x8d\xe4\xbd\x9c";

pub inline fn cString(text: [:0]const u8) [*c]const u8 {
    return mcp.constPtr(text);
}

pub fn addProperty(tool: ?*mcp.CJson, name: [:0]const u8, desc: [:0]const u8, property_type: [:0]const u8, required: bool) void {
    mcp.infoAddProperty(
        tool,
        cString(name),
        cString(desc),
        cString(property_type),
        @intFromBool(required),
    );
}

pub fn createEnumProperty(desc: [:0]const u8, values: []const [:0]const u8) ?*mcp.CJson {
    const property = mcp.json.createObject() orelse return null;
    const enum_array = mcp.json.createArray() orelse {
        mcp.json.delete(property);
        return null;
    };

    _ = mcp.json.addStringToObject(property, cString(field_type), cString(type_string));
    _ = mcp.json.addStringToObject(property, cString(field_description), cString(desc));

    for (values) |value| {
        const item = mcp.json.createString(cString(value)) orelse {
            mcp.json.delete(enum_array);
            mcp.json.delete(property);
            return null;
        };
        _ = mcp.json.addItemToArray(enum_array, item);
    }

    _ = mcp.json.addItemToObject(property, cString(field_enum), enum_array);
    return property;
}

pub fn addEnumProperty(tool: ?*mcp.CJson, name: [:0]const u8, desc: [:0]const u8, values: []const [:0]const u8, required: bool) void {
    const property = createEnumProperty(desc, values) orelse return;
    mcp.infoAddJsonProperty(tool, cString(name), property, @intFromBool(required));
}

pub fn stringArg(args: ?*mcp.CJson, name: [:0]const u8) ?[*c]u8 {
    const item = mcp.callArgsGet(args, cString(name));
    if (item == null or mcp.json.isString(item) == 0) {
        return null;
    }

    return item.*.valuestring;
}

pub fn atoi(text: [*c]const u8) c_int {
    if (text == null) {
        return 0;
    }

    var index: usize = 0;
    while (text[index] == ' ' or text[index] == '\t' or text[index] == '\n' or text[index] == '\r' or text[index] == '\x0b' or text[index] == '\x0c') {
        index += 1;
    }

    var sign: i64 = 1;
    if (text[index] == '-') {
        sign = -1;
        index += 1;
    } else if (text[index] == '+') {
        index += 1;
    }

    var value: i64 = 0;
    while (text[index] >= '0' and text[index] <= '9') {
        value = value * 10 + @as(i64, text[index] - '0');
        if (value > std.math.maxInt(c_int)) {
            value = std.math.maxInt(c_int);
            break;
        }
        index += 1;
    }

    const signed_value = value * sign;
    if (signed_value < std.math.minInt(c_int)) {
        return std.math.minInt(c_int);
    }
    if (signed_value > std.math.maxInt(c_int)) {
        return std.math.maxInt(c_int);
    }
    return @intCast(signed_value);
}

pub fn textResult(name: [*c]const u8, text: [*c]const u8) ?*mcp.CJson {
    const result = mcp.callResultCreate(name) orelse return null;
    const content_array = mcp.json.createArray() orelse {
        mcp.json.delete(result);
        return null;
    };
    const content_item = mcp.json.createObject() orelse {
        mcp.json.delete(content_array);
        mcp.json.delete(result);
        return null;
    };

    _ = mcp.json.addStringToObject(content_item, cString(field_type), cString(result_text_type));
    _ = mcp.json.addStringToObject(content_item, cString(field_text), text);
    _ = mcp.json.addItemToArray(content_array, content_item);
    _ = mcp.json.addItemToObject(result, cString(field_content), content_array);
    _ = mcp.json.addBoolToObject(result, cString(field_is_error), 0);

    return result;
}

pub fn completedResult(name: [*c]const u8) ?*mcp.CJson {
    return textResult(name, cString(completed_text));
}

pub fn imageUrlResult(url: [*c]const u8) ?*mcp.CJson {
    const result = mcp.json.createObject() orelse return null;
    const content_array = mcp.json.createArray() orelse {
        mcp.json.delete(result);
        return null;
    };
    const content_item = mcp.json.createObject() orelse {
        mcp.json.delete(content_array);
        mcp.json.delete(result);
        return null;
    };

    const has_url = url != null and url[0] != 0;
    const data_value: [*c]const u8 = if (has_url) url else cString("");

    _ = mcp.json.addStringToObject(content_item, cString(field_type), cString(result_image_type));
    _ = mcp.json.addStringToObject(content_item, cString(field_data), data_value);
    _ = mcp.json.addStringToObject(content_item, cString(field_mime_type), cString(image_mime_type_url));
    _ = mcp.json.addItemToArray(content_array, content_item);
    _ = mcp.json.addItemToObject(result, cString(field_content), content_array);
    _ = mcp.json.addBoolToObject(result, cString(field_is_error), @as(c_int, if (has_url) 0 else 1));

    return result;
}
