//! modules/ebus Zig package.

pub const c = @import("bindings.zig");

pub const OK = c.OK;
pub const ERROR = c.ERROR;
pub const EVENT_ALL = c.EVENT_ALL;
pub const EVENT_CODE_RESERVED = c.EVENT_CODE_RESERVED;

pub const Handle = c.Handle;
pub const Channel = c.Channel;
pub const SubscribeType = c.SubscribeType;
pub const ChannelCallback = c.ChannelCallback;

pub const subscriber_type_sync = c.subscriber_type_sync;
pub const subscriber_type_async = c.subscriber_type_async;

pub const init = c.init;
pub const create = c.create;
pub const destroy = c.destroy;
pub const channelCreateAttach = c.channelCreateAttach;
pub const channelBind = c.channelBind;
pub const subscribe = c.subscribe;
pub const unsubscribe = c.unsubscribe;
pub const publish = c.publish;
pub const publishAsync = c.publishAsync;
