// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file fuzz_mqtt_decode.c
 * @brief libFuzzer harness for the MQTT 3.1.1 decoders.
 *
 * Every byte these functions read arrives from the broker over the network,
 * so they are the client's untrusted-input boundary. The harness hands the
 * same input to each decoder; on success it touches the spans a decoder
 * returned (topic, payload) so ASan reports a span that points outside the
 * input rather than letting it pass unread.
 */

#include <stddef.h>
#include <stdint.h>

#include "mqtt_codec.h"

static volatile uint8_t sink;

static void touch(const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    for (size_t i = 0; i < n; i++) sink ^= b[i];
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    eos_mqtt_header_t hdr;
    if (eos_mqtt_parse_header(data, size, &hdr) == EOS_MQTT_OK)
        touch(data, hdr.header_len + hdr.remaining_length);

    eos_mqtt_connack_t ca;
    (void)eos_mqtt_decode_connack(data, size, &ca);

    eos_mqtt_publish_t pub;
    if (eos_mqtt_decode_publish(data, size, &pub) == EOS_MQTT_OK) {
        touch(pub.topic, pub.topic_len);
        touch(pub.payload, pub.payload_len);
    }

    static const uint8_t id_types[] = {
        EOS_MQTT_PKT_PUBACK, EOS_MQTT_PKT_UNSUBACK,
    };
    for (size_t i = 0; i < sizeof(id_types); i++) {
        uint16_t id;
        (void)eos_mqtt_decode_packet_id(data, size, id_types[i], &id);
    }

    eos_mqtt_suback_t sa;
    (void)eos_mqtt_decode_suback(data, size, &sa);
    return 0;
}
