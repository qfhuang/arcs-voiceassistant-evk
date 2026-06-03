//! voiceassistant project-level Zig package.
//! Import as `@import("pdk")` from app-level Zig targets.

pub const c = struct {
    pub const msg = @import("bindings/framework/pdk_msg.zig");
    pub const app_datas = @import("bindings/category/app_datas.zig");
    pub const player = @import("bindings/category/pdk_player_comm.zig");
    pub const cloud = @import("bindings/server/pdk_cloud.zig");
    pub const mcp = @import("bindings/server/mcp.zig");
    pub const kv = @import("bindings/middleware/kv.zig");
    pub const button = @import("bindings/middleware/button.zig");
    pub const alarm = @import("bindings/middleware/alarm.zig");
    pub const tone = @import("bindings/middleware/tone.zig");
};

pub const msg_bus = @import("hal/msg_bus.zig");
pub const mcp = @import("mcp/helper.zig");

pub const MsgId = c.msg.MsgId;
pub const ButtonAction = c.msg.ButtonAction;
pub const ButtonEvent = c.msg.ButtonEvent;
