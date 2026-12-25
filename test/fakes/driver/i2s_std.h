#pragma once
#include "../esp_err.h"

struct i2s_event_data_t {};
using i2s_chan_handle_t = int*;  // a csatorna; az értéke: 1 fut, 0 áll
using i2s_isr_callback_t = bool (*)(i2s_chan_handle_t, i2s_event_data_t*, void*);
struct i2s_event_callbacks_t {
  i2s_isr_callback_t on_recv, on_recv_q_ovf, on_sent, on_send_q_ovf;
};
namespace fake {
inline i2s_event_callbacks_t i2sCallbacks = {};
}
inline esp_err_t i2s_channel_disable(i2s_chan_handle_t channel) {
  if (!*channel) return ESP_ERR_INVALID_STATE;
  return *channel = 0, ESP_OK;
}
inline esp_err_t i2s_channel_enable(i2s_chan_handle_t channel) {
  if (*channel) return ESP_ERR_INVALID_STATE;
  return *channel = 1, ESP_OK;
}
// A valódi driver is csak álló csatornán engedi.
inline esp_err_t i2s_channel_register_event_callback(i2s_chan_handle_t channel, const i2s_event_callbacks_t* callbacks, void*) {
  if (*channel) return ESP_ERR_INVALID_STATE;
  return fake::i2sCallbacks = *callbacks, ESP_OK;
}
