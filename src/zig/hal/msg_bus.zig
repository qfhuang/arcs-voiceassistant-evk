//! Zig-friendly helpers for the PDK message bus.

const msg = @import("../bindings/framework/pdk_msg.zig");

pub const MsgId = msg.MsgId;
pub const Callback = msg.Callback;

pub inline fn makeId(msg_domain: u32, msg_event: u32) MsgId {
    return msg.msgId(msg_domain, msg_event);
}

pub inline fn domain(msg_id: MsgId) u32 {
    return msg.msgDomain(msg_id);
}

pub inline fn event(msg_id: MsgId) u32 {
    return msg.msgEvent(msg_id);
}
