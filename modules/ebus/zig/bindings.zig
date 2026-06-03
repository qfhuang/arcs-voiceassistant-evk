//! Zig bindings for modules/ebus/include/ebus/ebus.h.
//! Contract owner: modules/ebus.

const c = @cImport({
    @cInclude("stdint.h");
    @cInclude("ebus/ebus.h");
});

pub const c_api = c;

pub const OK: c_int = c.EBUS_OK;
pub const ERROR: c_int = c.EBUS_ERROR;
pub const EVENT_ALL: u32 = c.EBUS_EVENT_ALL;
pub const EVENT_CODE_RESERVED: u32 = c.EBUS_EVENT_CODE_RESERVED;

pub const Handle = c.ebus_handle_t;
pub const Channel = c.ebus_chn_t;
pub const SubscribeType = c.ebus_subscribe_type_e;
pub const ChannelCallback = c.ebus_chn_cb_t;

pub const subscriber_type_sync: SubscribeType = c.EBUS_SUBSCRIBER_TYPE_SYNC;
pub const subscriber_type_async: SubscribeType = c.EBUS_SUBSCRIBER_TYPE_ASYNC;

pub const init = c.ebus_init;
pub const create = c.ebus_create;
pub const destroy = c.ebus_destroy;
pub const channelCreateAttach = c.ebus_chn_create_attach;
pub const channelBind = c.ebus_chn_bind;
pub const subscribe = c.ebus_message_subscribe;
pub const unsubscribe = c.ebus_message_unsubscribe;
pub const publish = c.ebus_message_pub;
pub const publishAsync = c.ebus_message_pub_async;
