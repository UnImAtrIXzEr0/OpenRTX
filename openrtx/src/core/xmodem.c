/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "drivers/usb_vcom.h"
#include <stdbool.h>
#include <stdlib.h>
#include "core/xmodem.h"
#include <string.h>
#include "core/crc.h"
#include "interfaces/delays.h"

#define SOH     (0x01)  // start of 128-byte data packet
#define STX     (0x02)  // start of 1024-byte data packet
#define EOT     (0x04)  // End Of Transmission
#define ACK     (0x06)  // ACKnowledge, receive OK
#define NAK     (0x15)  // Negative ACKnowledge, receiver ERROR, retry
#define CAN     (0x18)  // two CAN in succession will abort transfer
#define CRC     (0x43)  // 'C' == 0x43, request 16-bit CRC, use in place of first NAK for CRC mode
#define ABT1    (0x41)  // 'A' == 0x41, assume try abort by user typing
#define ABT2    (0x61)  // 'a' == 0x61, assume try abort by user typing

/**
 * @internal
 * Collect a given amount of data from serial port.
 *
 * @param ptr: pointer to destination buffer.
 * @param size: number of bytes to be retrieved.
 */
static void waitForData(uint8_t *ptr, size_t size)
{
    size_t curSize = 0;

    while(curSize < size)
    {
        ssize_t recvd = vcom_readBlock(ptr + curSize, size - curSize);
        if(recvd >= 0) curSize += recvd;
    }
}


void xmodem_sendPacket(const void *data, size_t size, uint8_t blockNum)
{
    // Bad payload size, null block number or null data pointer: do not send
    if(((size != 128) && (size != 1024)) || (data == NULL))
    {
        return;
    }

    uint8_t buf[3] = {SOH, 0x00, 0x00};

    // Override header to STX for 1kB packets
    if(size > 128)
    {
        buf[0] = STX;
    }

    // Sequence number
    buf[1] = blockNum;
    buf[2] = blockNum ^ 0xFF;

    uint16_t crc = crc_ccitt(data, size);

    // Send header, then data and finally CRC
    vcom_writeBlock(buf, 3);
    vcom_writeBlock(data, size);

    buf[0] = crc >> 8;
    buf[1] = crc & 0xFF;
    vcom_writeBlock(buf, 2);
}

/**
 * @internal
 * Wait for the start of a packet. Bytes other than a packet header, an end of
 * transmission or a cancel request are discarded.
 *
 * @param timeout: maximum waiting time in ms, negative to wait forever.
 * @return the header byte received or zero on timeout.
 */
static uint8_t waitForHeader(long long timeout)
{
    long long start = getTick();

    while((timeout < 0) || ((getTick() - start) < timeout))
    {
        uint8_t status = 0;
        if(vcom_readBlock(&status, 1) <= 0)
        {
            delayMs(1);
            continue;
        }

        if((status == SOH) || (status == STX) || (status == EOT) ||
           (status == CAN))
            return status;
    }

    return 0;
}

/**
 * @internal
 * Receive the remainder of a packet whose header byte has already been read.
 *
 * @return number of payload bytes received or zero in case of errors.
 */
#define XMODEM_DUPLICATE ((size_t) -1)

static size_t receivePacketBody(uint8_t status, void *data,
                                uint8_t expectedBlockNum)
{
    // Get sequence number
    uint8_t seq[2] = {0};
    waitForData(seq, 2);

    // Determine payload size and get data
    size_t blockSize = 128;
    if(status == STX) blockSize = 1024;
    waitForData(((uint8_t *) data), blockSize);

    // Get CRC
    uint8_t crc[2] = {0};
    waitForData(crc, 2);

    // First sanity check: sequence number
    if((seq[0] ^ seq[1]) != 0xFF)  return 0;

    // Second sanity check: CRC
    uint16_t dataCrc = crc_ccitt(data, blockSize);
    if((crc[0] != (dataCrc >> 8)) || (crc[1] != (dataCrc & 0xFF))) return 0;

    // Repeated packet, our ACK got lost: acknowledge again, drop the data
    if(seq[0] == (uint8_t) (expectedBlockNum - 1)) return XMODEM_DUPLICATE;
    if(expectedBlockNum != seq[0]) return 0;

    return blockSize;
}

size_t xmodem_receivePacket(void* data, uint8_t expectedBlockNum)
{
    uint8_t status = 0;
    while((status != STX) && (status != SOH))
        status = waitForHeader(-1);

    size_t ret = receivePacketBody(status, data, expectedBlockNum);
    return (ret == XMODEM_DUPLICATE) ? 0 : ret;
}

ssize_t xmodem_sendData(size_t size, int (*callback)(uint8_t *, size_t))
{
    // Wait for the start command from the receiver, only CRC mode is supported.
    uint8_t cmd = 0;
    while(cmd != CRC)
    {
        waitForData(&cmd, 1);
    }

    // Send data.
    static uint8_t dataBuf[1024];
    uint8_t blockNum = 1;
    size_t  sentSize = 0;

    while(sentSize < size)
    {
        size_t remaining = size - sentSize;
        size_t dataSize  = 1024;
        if(remaining < dataSize) dataSize = remaining;

        // Request data, stop transfer on failure
        if(callback(dataBuf, dataSize) < 0)
        {
            cmd = CAN;
            vcom_writeBlock(&cmd, 1);
            vcom_writeBlock(&cmd, 1);
            return -1;
        }

        // Pad data to 128 or 1024 bytes, if necessary
        size_t blockSize = 1024;
        if(dataSize <= 128) blockSize = 128;
        memset(dataBuf + dataSize, 0x1A, blockSize - dataSize);

        // Send packet and wait for ACK, resend on NACK. The receiver may
        // end the transfer early by sending CAN.
        bool ok = false;
        do
        {
            xmodem_sendPacket(dataBuf, blockSize, blockNum);

            cmd = 0;
            while((cmd != ACK) && (cmd != NAK) && (cmd != CAN))
            {
                waitForData(&cmd, 1);
            }

            if(cmd == CAN)
                return sentSize;

            if(cmd == ACK)
                ok = true;
        }
        while(ok == false);

        sentSize += dataSize;
        blockNum++;
    }

    // End of transfer
    cmd = EOT;
    vcom_writeBlock(&cmd, 1);
    while(cmd != ACK)
    {
        waitForData(&cmd, 1);
    }

    return sentSize;
}

ssize_t xmodem_receiveData(size_t size, void (*callback)(uint8_t *, size_t))
{
    static uint8_t dataBuf[1024];
    uint8_t command  = 0;
    uint8_t blockNum = 1;
    size_t  rcvdSize = 0;
    uint8_t status   = 0;

    // Request data transfer in CRC mode, repeat the request until the sender
    // starts, so the sender may be started after the receiver.
    while((status != SOH) && (status != STX))
    {
        command = CRC;
        vcom_writeBlock(&command, 1);
        status = waitForHeader(1000);
        if(status == CAN)
            return -1;
    }

    // The sender may end the transfer early with EOT, the data received so
    // far is kept.
    while(rcvdSize < size)
    {
        if(status == 0)
            status = waitForHeader(-1);

        if(status == EOT)
        {
            command = ACK;
            vcom_writeBlock(&command, 1);
            return rcvdSize;
        }

        if(status == CAN)
            return rcvdSize;

        size_t blockSize = receivePacketBody(status, dataBuf, blockNum);
        status = 0;

        if(blockSize == XMODEM_DUPLICATE)
        {
            command = ACK;
        }
        else if(blockSize == 0)
        {
            // Bad packet, send NACK
            command = NAK;
        }
        else
        {
            // New data arrived
            size_t delta = size - rcvdSize;
            if(blockSize < delta) delta = blockSize;
            callback(dataBuf, delta);

            rcvdSize += delta;
            blockNum++;

            // ACK and go on
            command = ACK;
        }

        vcom_writeBlock(&command, 1);
    }

    // Wait for EOT from the sender, ACK and return
    while(status != EOT)
    {
        status = waitForHeader(-1);
    }

    command = ACK;
    vcom_writeBlock(&command, 1);

    return rcvdSize;
}
