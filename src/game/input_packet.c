#include "input_packet.h"
#include "file_bytes.h"

StccInputPacket stcc_encode_input(const StccControlSample *input) {
    StccInputPacket packet = {0};
    stcc_write_le16(packet.bytes + 2, (uint16_t)~input->held);
    packet.bytes[4] = input->axes.steering.value;
    packet.bytes[5] = input->axes.auxiliary;
    packet.bytes[6] = input->axes.accelerator.value;
    packet.bytes[7] = input->axes.brake.value;
    return packet;
}

StccControlSample stcc_decode_input(const StccInputPacket *packet) {
    StccControlSample sample;
    sample.held = (uint16_t)~stcc_read_le16(packet->bytes + 2);
    sample.axes.steering = (StccAxisReading){packet->bytes[4], true};
    sample.axes.auxiliary = packet->bytes[5];
    sample.axes.accelerator = (StccAxisReading){packet->bytes[6], true};
    sample.axes.brake = (StccAxisReading){packet->bytes[7], true};
    return sample;
}
