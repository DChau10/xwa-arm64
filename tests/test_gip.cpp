/*
 * Copyright (C) 2026 Dylan Chau
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#include "doctest/doctest.h"

#include "controller/gip.h"
#include "utils/bytes.h"

#include <array>
#include <cstring>
#include <vector>

namespace {

/*
 * Concrete GIP device that records every callback the protocol layer
 * dispatches, plus every packet the device tries to send, so tests can
 * assert on the exact wire format.
 */
class RecordingGipDevice : public GipDevice
{
public:
    RecordingGipDevice()
        : GipDevice(
            [this](const Bytes &data)
            {
                sent.push_back(data);
                return true;
            })
    {
    }

    std::vector<Bytes> sent;

    // deviceAnnounced
    bool announced = false;
    uint8_t announcedId = 0xFF;
    std::array<uint8_t, 6> mac = {};
    uint16_t vendorId = 0;
    uint16_t productId = 0;

    // statusReceived
    bool statusCalled = false;
    uint8_t batteryLevel = 0;
    uint8_t batteryType = 0;
    uint8_t connectionInfo = 0;

    // guideButtonPressed
    bool guideCalled = false;
    uint8_t guidePressed = 0;

    // serialNumberReceived
    bool serialCalled = false;
    std::array<char, 14> serial = {};

    // inputReceived
    bool inputCalled = false;
    uint16_t buttonsRaw = 0xFFFF;
    int16_t stickLeftX = 0;
    int16_t stickLeftY = 0;
    bool sharePressed = false;

    // Wrappers exposing protected members to the tests
    bool setPower(uint8_t id, uint8_t mode)
    {
        return setPowerMode(id, static_cast<PowerMode>(mode));
    }

    bool rumble(uint8_t left, uint8_t right)
    {
        RumbleData data = {};
        data.left = left;
        data.right = right;
        return performRumble(data);
    }

    bool led(uint8_t modeByte, uint8_t brightness)
    {
        LedModeData data = {};
        data.mode = modeByte;
        data.brightness = brightness;
        return setLedMode(data);
    }

    bool stop()
    {
        return stopRumble();
    }

    bool requestSerial()
    {
        return requestSerialNumber();
    }

protected:
    void deviceAnnounced(uint8_t id, const AnnounceData *announce) override
    {
        announced = true;
        announcedId = id;
        std::memcpy(mac.data(), announce->macAddress, mac.size());
        vendorId = announce->vendorId;
        productId = announce->productId;
    }

    void statusReceived(uint8_t id, const StatusData *status) override
    {
        statusCalled = true;
        batteryLevel = status->batteryLevel;
        batteryType = status->batteryType;
        connectionInfo = status->connectionInfo;
    }

    void guideButtonPressed(const GuideButtonData *button) override
    {
        guideCalled = true;
        guidePressed = button->pressed;
    }

    void serialNumberReceived(const SerialData *serial) override
    {
        serialCalled = true;
        std::memcpy(this->serial.data(), serial->serialNumber, this->serial.size());
    }

    void inputReceived(const InputData *input, bool share) override
    {
        inputCalled = true;
        buttonsRaw = input->buttons.raw;
        stickLeftX = input->stickLeftX;
        stickLeftY = input->stickLeftY;
        sharePressed = share;
    }
};

/*
 * Builds a GIP packet: 4-byte frame header followed by the payload.
 *
 * Frame layout (MSVC bitfields allocate low-order bits first):
 *   byte 0: command
 *   byte 1: deviceId | (type << 4)
 *   byte 2: sequence
 *   byte 3: length
 */
Bytes makePacket(
    uint8_t command,
    uint8_t deviceId,
    uint8_t type,
    uint8_t sequence,
    uint8_t length,
    const Bytes &payload
) {
    Bytes packet;
    packet.append(command);
    packet.append(static_cast<uint8_t>(deviceId | (type << 4)));
    packet.append(sequence);
    packet.append(length);
    packet.append(payload);
    return packet;
}

} // namespace

TEST_CASE("handlePacket ignores packets shorter than the frame header")
{
    RecordingGipDevice device;

    CHECK(device.handlePacket(Bytes{ 0x20, 0x00, 0x01 }));
    CHECK(device.sent.empty());
    CHECK_FALSE(device.announced);
    CHECK_FALSE(device.inputCalled);
}

TEST_CASE("handlePacket ignores packets from accessories (deviceId > 0)")
{
    RecordingGipDevice device;

    const Bytes payload(28);
    const Bytes packet = makePacket(0x02, 3, 0x00, 0x01, 28, payload);
    CHECK(device.handlePacket(packet));

    CHECK_FALSE(device.announced);
    CHECK(device.sent.empty());
}

TEST_CASE("handlePacket rejects payloads whose length does not match the command")
{
    RecordingGipDevice device;

    // CMD_ANNOUNCE expects exactly 28 payload bytes
    const Bytes shortAnnounce(27);
    CHECK(device.handlePacket(makePacket(0x02, 0, 0x00, 0x01, 27, shortAnnounce)));
    CHECK_FALSE(device.announced);

    // CMD_INPUT accepts anything >= 14 bytes
    const Bytes input(14);
    CHECK(device.handlePacket(makePacket(0x20, 0, 0x00, 0x01, 14, input)));
    CHECK(device.inputCalled);
}

TEST_CASE("setPowerMode encodes a REQUEST frame with the mode byte")
{
    RecordingGipDevice device;
    REQUIRE(device.setPower(2, 0x01)); // POWER_SLEEP

    REQUIRE(device.sent.size() == 1);
    const Bytes &out = device.sent[0];
    REQUIRE(out.size() == 5);

    CHECK(out[0] == 0x05);                 // CMD_POWER_MODE
    CHECK(out[1] == (2 | (0x02 << 4)));    // deviceId 2 | TYPE_REQUEST << 4
    CHECK(out[2] == 0x01);                 // first sequence number
    CHECK(out[3] == 0x01);                 // length = sizeof(uint8_t)
    CHECK(out[4] == 0x01);                 // mode byte
}

TEST_CASE("performRumble encodes a COMMAND frame with the 9-byte rumble payload")
{
    RecordingGipDevice device;
    REQUIRE(device.rumble(0x10, 0x20));

    REQUIRE(device.sent.size() == 1);
    const Bytes &out = device.sent[0];
    REQUIRE(out.size() == 4 + 9);

    CHECK(out[0] == 0x09);  // CMD_RUMBLE
    CHECK(out[1] == 0x00);  // deviceId 0 | TYPE_COMMAND << 4
    CHECK(out[2] == 0x01);  // sequence
    CHECK(out[3] == 0x09);  // length = sizeof(RumbleData)

    // RumbleData defaults: unknown=0, motors=0x0f, triggers=0,
    // duration=0xff, delay=0, repeat=0xeb
    CHECK(out[4] == 0x00);  // unknown
    CHECK(out[5] == 0x0f);  // motors
    CHECK(out[6] == 0x00);  // leftTrigger
    CHECK(out[7] == 0x00);  // rightTrigger
    CHECK(out[8] == 0x10);  // left
    CHECK(out[9] == 0x20);  // right
    CHECK(out[10] == 0xff); // duration
    CHECK(out[11] == 0x00); // delay
    CHECK(out[12] == 0xeb); // repeat
}

TEST_CASE("stopRumble sends the default stop payload")
{
    RecordingGipDevice device;
    REQUIRE(device.stop());

    const Bytes &out = device.sent[0];
    REQUIRE(out.size() == 13);
    CHECK(out[8] == 0x00);  // left
    CHECK(out[9] == 0x00);  // right
    CHECK(out[10] == 0xff); // duration
    CHECK(out[12] == 0xeb); // repeat
}

TEST_CASE("setLedMode encodes a REQUEST frame with the LED payload")
{
    RecordingGipDevice device;
    REQUIRE(device.led(0x01, 0x80));

    const Bytes &out = device.sent[0];
    REQUIRE(out.size() == 7);
    CHECK(out[0] == 0x0a);  // CMD_LED_MODE
    CHECK(out[1] == 0x20);  // deviceId 0 | TYPE_REQUEST << 4
    CHECK(out[3] == 0x03);  // length = sizeof(LedModeData)
    CHECK(out[5] == 0x01);  // mode
    CHECK(out[6] == 0x80);  // brightness
}

TEST_CASE("requestSerialNumber encodes a REQUEST|ACK frame")
{
    RecordingGipDevice device;
    REQUIRE(device.requestSerial());

    const Bytes &out = device.sent[0];
    REQUIRE(out.size() == 5);
    CHECK(out[0] == 0x1e);                        // CMD_SERIAL_NUM
    CHECK(out[1] == (0 | ((0x02 | 0x01) << 4)));  // TYPE_REQUEST | TYPE_ACK
    CHECK(out[3] == 0x01);                        // length
    CHECK(out[4] == 0x04);                        // magic byte
}

TEST_CASE("handlePacket dispatches CMD_ANNOUNCE")
{
    RecordingGipDevice device;

    const uint8_t payload[28] = {
        0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, // MAC address
        0x00, 0x00,                         // unknown
        0x5E, 0x04,                         // vendorId 0x045E (little-endian)
        0x12, 0x0B,                         // productId 0x0B12 (little-endian)
        0x01, 0x00, 0x02, 0x00, 0x03, 0x00, 0x04, 0x00, // firmware version
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00  // hardware version
    };

    const Bytes packet = makePacket(
        0x02, 0, 0x00, 0x01, 28,
        Bytes(payload, payload + sizeof(payload))
    );
    CHECK(device.handlePacket(packet));

    CHECK(device.announced);
    CHECK(device.announcedId == 0);
    CHECK(device.mac == (std::array<uint8_t, 6>{ 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB }));
    CHECK(device.vendorId == 0x045E);
    CHECK(device.productId == 0x0B12);
}

TEST_CASE("handlePacket dispatches CMD_STATUS")
{
    RecordingGipDevice device;

    // StatusData bitfields: batteryLevel:2 | batteryType:2 | connectionInfo:4
    // FULL(3) | CHARGING(0) << 2 | 1 << 4 = 0x13
    const Bytes payload = { 0x13, 0x00, 0x00, 0x00 };
    const Bytes packet = makePacket(0x03, 0, 0x00, 0x01, 4, payload);
    CHECK(device.handlePacket(packet));

    CHECK(device.statusCalled);
    CHECK(device.batteryLevel == 0x03);
    CHECK(device.batteryType == 0x00);
    CHECK(device.connectionInfo == 0x01);
}

TEST_CASE("handlePacket dispatches CMD_GUIDE_BTN")
{
    RecordingGipDevice device;

    const Bytes payload = { 0x01, 0x00 };
    const Bytes packet = makePacket(0x07, 0, 0x00, 0x01, 2, payload);
    CHECK(device.handlePacket(packet));

    CHECK(device.guideCalled);
    CHECK(device.guidePressed == 0x01);
}

TEST_CASE("handlePacket dispatches CMD_SERIAL_NUM")
{
    RecordingGipDevice device;

    Bytes payload;
    payload.append(static_cast<uint16_t>(0)); // unknown
    for (uint8_t c = 'A'; c <= 'N'; ++c)
    {
        payload.append(c);
    }
    REQUIRE(payload.size() == 16);

    const Bytes packet = makePacket(0x1e, 0, 0x00, 0x01, 16, payload);
    CHECK(device.handlePacket(packet));

    CHECK(device.serialCalled);
    CHECK(device.serial[0] == 'A');
    CHECK(device.serial[13] == 'N');
}

TEST_CASE("handlePacket dispatches CMD_INPUT with button and stick state")
{
    RecordingGipDevice device;

    Bytes payload;
    payload.append(static_cast<uint16_t>(0x0010)); // 'a' button (bit 4)
    payload.append(static_cast<uint16_t>(0xFFFF)); // triggerLeft
    payload.append(static_cast<uint16_t>(0x0080)); // triggerRight
    payload.append(static_cast<int16_t>(-12345));  // stickLeftX
    payload.append(static_cast<int16_t>(1234));    // stickLeftY
    payload.append(static_cast<int16_t>(-7));      // stickRightX
    payload.append(static_cast<int16_t>(7));       // stickRightY
    REQUIRE(payload.size() == 14);

    const Bytes packet = makePacket(0x20, 0, 0x00, 0x01, 14, payload);
    CHECK(device.handlePacket(packet));

    CHECK(device.inputCalled);
    CHECK(device.buttonsRaw == 0x0010);
    CHECK(device.stickLeftX == -12345);
    CHECK(device.stickLeftY == 1234);
    CHECK_FALSE(device.sharePressed);
}

TEST_CASE("handlePacket detects the share button in extended input packets")
{
    RecordingGipDevice device;

    Bytes payload;
    payload.pad(18);                           // bytes 0..17 zeroed
    payload.append(static_cast<uint8_t>(0x01)); // byte 18: share bit set
    payload.pad(11);                           // 30 bytes total (>= 26 branch)
    REQUIRE(payload.size() == 30);

    const Bytes packet = makePacket(0x20, 0, 0x00, 0x01, 30, payload);
    CHECK(device.handlePacket(packet));

    CHECK(device.inputCalled);
    CHECK(device.sharePressed);
}

TEST_CASE("handlePacket acknowledges packets carrying the ACK type bit")
{
    RecordingGipDevice device;

    // Frame from the controller: command 0x03, deviceId 0, type ACK(1),
    // sequence 7, length 0
    const Bytes packet = makePacket(0x03, 0, 0x01, 0x07, 0, Bytes());
    CHECK(device.handlePacket(packet));

    REQUIRE(device.sent.size() == 1);
    const Bytes &ack = device.sent[0];
    REQUIRE(ack.size() == 13); // header(4) + pad(1) + frame(4) + pad(4)

    CHECK(ack[0] == 0x01); // CMD_ACKNOWLEDGE
    CHECK(ack[1] == 0x20); // deviceId 0 | TYPE_REQUEST << 4
    CHECK(ack[2] == 0x07); // echoes the incoming sequence
    CHECK(ack[3] == 0x09); // sizeof(Frame) + 5
    CHECK(ack[4] == 0x00); // alignment pad

    // Forwarded frame: type becomes REQUEST, sequence becomes the old
    // length (0 here), length becomes 0
    CHECK(ack[5] == 0x03); // command
    CHECK(ack[6] == 0x20); // deviceId 0 | TYPE_REQUEST << 4
    CHECK(ack[7] == 0x00); // sequence = old length
    CHECK(ack[8] == 0x00); // length = 0
    CHECK(ack[9] == 0x00); // trailing pad
    CHECK(ack[12] == 0x00);
}

TEST_CASE("sequence numbers wrap from 0xFF back to 0x01")
{
    RecordingGipDevice device;

    for (int i = 0; i < 256; ++i)
    {
        REQUIRE(device.setPower(0, 0x00));
    }
    REQUIRE(device.sent.size() == 256);

    // Calls 1..255 use sequence numbers 1..255; the 256th wraps to 1
    CHECK(device.sent[0][2] == 0x01);
    CHECK(device.sent[254][2] == 0xFF);
    CHECK(device.sent[255][2] == 0x01);
}
