// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file net.h
 * @brief EoS Networking Abstraction
 *
 * Transport-agnostic socket API, HTTP client, MQTT client, and mDNS.
 * Works over WiFi, Ethernet, BLE, or cellular transports.
 */

#ifndef EOS_NET_H
#define EOS_NET_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <eos/eos_config.h>

#if EOS_ENABLE_NET

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================
 * Socket API
 * ============================================================ */

typedef enum {
    EOS_NET_TCP = 0,
    EOS_NET_UDP = 1,
} eos_net_proto_t;

typedef struct {
    uint32_t ip;        /* network byte order */
    uint16_t port;
} eos_net_addr_t;

typedef int eos_socket_t;

#define EOS_SOCKET_INVALID (-1)
#define EOS_NET_EOF        (-2)

int  eos_net_init(void);
void eos_net_deinit(void);

eos_socket_t eos_net_socket(eos_net_proto_t proto);
int  eos_net_connect(eos_socket_t sock, const eos_net_addr_t *addr);
int  eos_net_bind(eos_socket_t sock, uint16_t port);
int  eos_net_listen(eos_socket_t sock, int backlog);
eos_socket_t eos_net_accept(eos_socket_t sock, eos_net_addr_t *client_addr);
int  eos_net_send(eos_socket_t sock, const void *data, size_t len);
/* eos_net_recv / eos_net_recvfrom: wait up to timeout_ms for data; a
 * timeout_ms of 0 polls and returns at once. Returns the byte count (>0),
 * 0 on timeout (no data arrived within timeout_ms) or on receiving a valid
 * zero-length datagram (UDP), EOS_NET_EOF (-2) on orderly TCP close by the
 * peer (stream sockets only), or -1 on error. On UDP, eos_net_recvfrom
 * populates src even for zero-length datagrams. */
int  eos_net_recv(eos_socket_t sock, void *buf, size_t len, uint32_t timeout_ms);
int  eos_net_sendto(eos_socket_t sock, const void *data, size_t len,
                     const eos_net_addr_t *dest);
int  eos_net_recvfrom(eos_socket_t sock, void *buf, size_t len,
                       eos_net_addr_t *src, uint32_t timeout_ms);
int  eos_net_close(eos_socket_t sock);

/* DNS resolution */
int  eos_net_resolve(const char *hostname, uint32_t *ip);

/* ============================================================
 * HTTP Client
 * ============================================================ */

typedef struct {
    int      status_code;
    uint8_t *body;
    size_t   body_len;
    char     content_type[64];
} eos_http_response_t;

int eos_http_get(const char *url, eos_http_response_t *resp);
int eos_http_post(const char *url, const void *body, size_t body_len,
                   const char *content_type, eos_http_response_t *resp);
void eos_http_response_free(eos_http_response_t *resp);

/* ============================================================
 * MQTT Client
 * ============================================================ */

typedef struct {
    char     broker_host[128];
    uint16_t broker_port;
    char     client_id[64];
    char     username[64];
    char     password[64];
    uint16_t keepalive_sec;
} eos_mqtt_config_t;

/* Callback invoked when a matching PUBLISH packet arrives.
 *
 * Contract:
 * - 'topic' and 'payload' buffers are valid only for the duration of this
 *   synchronous callback. Callbacks needing data asynchronously must copy them.
 * - Callbacks must not invoke synchronous eos_mqtt_* operations (disconnect,
 *   publish, subscribe, unsubscribe, loop) on the same client; same-client
 *   reentrant calls are rejected, while cross-client operations are permitted.
 *   eos_mqtt_connect() is prohibited while any client callback is executing.
 */
typedef void (*eos_mqtt_msg_callback_t)(const char *topic,
                                         const uint8_t *payload,
                                         size_t payload_len, void *ctx);

typedef int eos_mqtt_handle_t;

#define EOS_MQTT_INVALID (-1)

#ifndef EOS_MQTT_FRAME_BUDGET_MS
#define EOS_MQTT_FRAME_BUDGET_MS 100u
#endif

#ifndef EOS_MQTT_DRAIN_BUDGET_MS
#define EOS_MQTT_DRAIN_BUDGET_MS 100u
#endif

/* MQTT 3.1.1 section 3.2 leaves "a reasonable amount of time" for the broker
 * to send CONNACK to the client. */
#ifndef EOS_MQTT_CONNACK_TIMEOUT_MS
#define EOS_MQTT_CONNACK_TIMEOUT_MS 5000u
#endif

eos_mqtt_handle_t eos_mqtt_connect(const eos_mqtt_config_t *cfg);
int  eos_mqtt_disconnect(eos_mqtt_handle_t handle);

/**
 * Publishes an MQTT message.
 *
 * For QoS 1, blocks waiting for PUBACK against an absolute monotonic ACK timeout
 * (EOS_MQTT_CONNACK_TIMEOUT_MS, default 5000 ms). Packet framing on this synchronous path
 * uses the full remaining ACK window to accommodate TCP fragmentation across high-latency links.
 * If a keep-alive response deadline expires while waiting for the ACK, a second bounded
 * drain phase (EOS_MQTT_DRAIN_BUDGET_MS, default 100 ms) may execute, giving an accurate worst-case
 * bound of EOS_MQTT_CONNACK_TIMEOUT_MS + EOS_MQTT_DRAIN_BUDGET_MS.
 */
int  eos_mqtt_publish(eos_mqtt_handle_t handle, const char *topic,
                       const void *payload, size_t len, uint8_t qos);

/**
 * Subscribes to an MQTT topic filter.
 *
 * Blocks waiting for SUBACK against an absolute monotonic ACK timeout
 * (EOS_MQTT_CONNACK_TIMEOUT_MS, default 5000 ms). Packet framing uses the full remaining
 * ACK window to preserve TCP fragmentation across multi-segment network arrivals.
 * If a keep-alive response deadline expires while waiting for the ACK, a second bounded
 * drain phase (EOS_MQTT_DRAIN_BUDGET_MS, default 100 ms) may execute, giving an accurate worst-case
 * bound of EOS_MQTT_CONNACK_TIMEOUT_MS + EOS_MQTT_DRAIN_BUDGET_MS.
 */
int  eos_mqtt_subscribe(eos_mqtt_handle_t handle, const char *topic,
                          uint8_t qos, eos_mqtt_msg_callback_t cb, void *ctx);

/**
 * Unsubscribes from an MQTT topic filter.
 *
 * Blocks waiting for UNSUBACK against an absolute monotonic ACK timeout
 * (EOS_MQTT_CONNACK_TIMEOUT_MS, default 5000 ms). If a keep-alive response deadline expires
 * while waiting for the ACK, a second bounded drain phase (EOS_MQTT_DRAIN_BUDGET_MS, default 100 ms)
 * may execute, giving an accurate worst-case bound of EOS_MQTT_CONNACK_TIMEOUT_MS + EOS_MQTT_DRAIN_BUDGET_MS.
 */
int  eos_mqtt_unsubscribe(eos_mqtt_handle_t handle, const char *topic);

/**
 * Processes inbound MQTT packets and keep-alive events.
 *
 * Timeout domains (timing budgets have default values that can be overridden at build time):
 * 1. Event loop poll & frame budget: Initial polling for incoming packet fixed-headers
 *    is bounded by timeout_ms. Once an initial fixed-header byte arrives, framing of
 *    the remaining packet bytes is allocated a dedicated bounding budget of
 *    EOS_MQTT_FRAME_BUDGET_MS (default 100 ms). Normal worst-case socket execution time is
 *    strictly bounded by timeout_ms + EOS_MQTT_FRAME_BUDGET_MS.
 * 2. Keep-alive drain budget: When a keep-alive response deadline expires, a drain phase
 *    runs against an absolute monotonic deadline bounded by EOS_MQTT_DRAIN_BUDGET_MS (default 100 ms).
 *    Total worst-case socket execution time during keep-alive expiry is bounded by
 *    timeout_ms + EOS_MQTT_FRAME_BUDGET_MS + EOS_MQTT_DRAIN_BUDGET_MS.
 * 3. Synchronous ACK timeout: Synchronous publish/subscribe/unsubscribe operations normally
 *    use an independent absolute ACK deadline (EOS_MQTT_CONNACK_TIMEOUT_MS, default 5000 ms) rather
 *    than the event-loop frame budget. If a keep-alive response deadline expires during the wait,
 *    a second bounded drain phase (EOS_MQTT_DRAIN_BUDGET_MS, default 100 ms) may execute, giving an
 *    accurate worst-case bound of EOS_MQTT_CONNACK_TIMEOUT_MS + EOS_MQTT_DRAIN_BUDGET_MS.
 *
 * Application callback execution is synchronous and excluded from socket timeouts.
 *
 * @param handle Valid MQTT client handle.
 * @param timeout_ms Maximum time (in ms) to poll for incoming packets.
 *                   If no data arrives, returns 0 within timeout_ms.
 * @return 0 on success (including idle timeout), -1 on error or connection loss.
 */
int  eos_mqtt_loop(eos_mqtt_handle_t handle, uint32_t timeout_ms);

/* ============================================================
 * mDNS
 * ============================================================ */

int eos_mdns_init(void);
void eos_mdns_deinit(void);
int eos_mdns_register(const char *service_name, const char *service_type,
                       uint16_t port);
int eos_mdns_resolve(const char *service_type, eos_net_addr_t *addr,
                      uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif /* EOS_ENABLE_NET */
#endif /* EOS_NET_H */
