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

/*
 * Timeouts, in ms. A transfer whose other end stops answering is given up,
 * so that the caller gets control back instead of waiting forever.
 */
#define START_TIMEOUT   60000   // Host starting the transfer
#define REPLY_TIMEOUT   10000   // Answer to a packet, next packet
#define DATA_TIMEOUT    2000    // Pause inside a packet
#define MAX_RETRIES     10      // Consecutive bad or missing packets

/**
 * @internal
 * Collect a given amount of data from serial port.
 *
 * @param ptr: pointer to destination buffer.
 * @param size: number of bytes to be retrieved.
 * @param timeout: maximum time without new data, in ms.
 * @return true if all the data arrived, false on timeout.
 */
static bool waitForData(uint8_t *ptr, size_t size, long long timeout)
{
    size_t    curSize = 0;
    long long last    = getTick();

    while(curSize < size)
    {
        ssize_t recvd = vcom_readBlock(ptr + curSize, size - curSize);
        if(recvd > 0)
        {
            curSize += recvd;
            last = getTick();
            continue;
        }

        if((getTick() - last) >= timeout)
            return false;

        delayMs(1);
    }

    return true;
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
    if(waitForData(seq, 2, DATA_TIMEOUT) == false) return 0;

    // Determine payload size and get data
    size_t blockSize = 128;
    if(status == STX) blockSize = 1024;
    if(waitForData(((uint8_t *) data), blockSize, DATA_TIMEOUT) == false)
        return 0;

    // Get CRC
    uint8_t crc[2] = {0};
    if(waitForData(crc, 2, DATA_TIMEOUT) == false) return 0;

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

/**
 * @internal
 * Tell the other end that the transfer is over, see the CAN definition.
 */
static void cancelTransfer()
{
    const uint8_t cmd[2] = { CAN, CAN };
    vcom_writeBlock(cmd, sizeof(cmd));
}

ssize_t xmodem_sendData(size_t size, int (*callback)(uint8_t *, size_t))
{
    // Wait for the start command from the receiver, only CRC mode is supported.
    uint8_t   cmd   = 0;
    long long start = getTick();
    while(cmd != CRC)
    {
        if(waitForData(&cmd, 1, DATA_TIMEOUT) == false)
        {
            if((getTick() - start) >= START_TIMEOUT)
                return -1;
        }
        else if(cmd == CAN)
        {
            return -1;
        }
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
            cancelTransfer();
            return -1;
        }

        // Pad data to 128 or 1024 bytes, if necessary
        size_t blockSize = 1024;
        if(dataSize <= 128) blockSize = 128;
        memset(dataBuf + dataSize, 0x1A, blockSize - dataSize);

        // Send packet and wait for ACK, resend on NACK or when no answer
        // comes. The receiver may end the transfer early by sending CAN; a
        // receiver that stays silent is given up.
        bool    ok      = false;
        uint8_t retries = 0;
        do
        {
            xmodem_sendPacket(dataBuf, blockSize, blockNum);

            cmd = 0;
            while((cmd != ACK) && (cmd != NAK) && (cmd != CAN))
            {
                if(waitForData(&cmd, 1, REPLY_TIMEOUT) == false)
                {
                    cmd = NAK;
                    retries += 1;
                }
            }

            if(cmd == CAN)
                return sentSize;

            if(cmd == ACK)
                ok = true;
            else if(retries >= MAX_RETRIES)
                return -1;
        }
        while(ok == false);

        sentSize += dataSize;
        blockNum++;
    }

    // End of transfer, do not wait forever for its acknowledge
    cmd = EOT;
    vcom_writeBlock(&cmd, 1);
    while(cmd != ACK)
    {
        if(waitForData(&cmd, 1, REPLY_TIMEOUT) == false)
            break;
    }

    return sentSize;
}

ssize_t xmodem_receiveData(size_t size, int (*callback)(uint8_t *, size_t))
{
    static uint8_t dataBuf[1024];
    uint8_t command  = 0;
    uint8_t blockNum = 1;
    size_t  rcvdSize = 0;
    uint8_t status   = 0;
    uint8_t retries  = 0;

    // Request data transfer in CRC mode, repeat the request until the sender
    // starts, so the sender may be started after the receiver. Give up if it
    // never does.
    long long start = getTick();
    while((status != SOH) && (status != STX))
    {
        if((getTick() - start) >= START_TIMEOUT)
            return -1;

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
            status = waitForHeader(REPLY_TIMEOUT);

        if(status == EOT)
        {
            command = ACK;
            vcom_writeBlock(&command, 1);
            return rcvdSize;
        }

        if(status == CAN)
            return rcvdSize;

        // No packet at all: ask again, the sender may be gone
        size_t blockSize = 0;
        if(status != 0)
            blockSize = receivePacketBody(status, dataBuf, blockNum);

        status = 0;

        if(blockSize == XMODEM_DUPLICATE)
        {
            command = ACK;
        }
        else if(blockSize == 0)
        {
            // Bad or missing packet, send NACK. Too many in a row: give up
            retries += 1;
            if(retries >= MAX_RETRIES)
            {
                cancelTransfer();
                return -1;
            }

            command = NAK;
        }
        else
        {
            // New data arrived
            size_t delta = size - rcvdSize;
            if(blockSize < delta) delta = blockSize;

            // The data was refused or could not be stored: end the transfer,
            // so the sender does not take it for a success
            if(callback(dataBuf, delta) < 0)
            {
                cancelTransfer();
                return -1;
            }

            rcvdSize += delta;
            blockNum++;
            retries = 0;

            // ACK and go on
            command = ACK;
        }

        vcom_writeBlock(&command, 1);
    }

    // Wait for EOT from the sender, ACK and return
    start = getTick();
    while((status != EOT) && ((getTick() - start) < REPLY_TIMEOUT))
    {
        status = waitForHeader(1000);
    }

    command = ACK;
    vcom_writeBlock(&command, 1);

    return rcvdSize;
}
