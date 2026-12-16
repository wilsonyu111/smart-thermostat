#ifndef PROCESS_MESSAGE_QUEUE_H
#define PROCESS_MESSAGE_QUEUE_H

#include <Arduino.h>

bool processMqtt(const char* topic, byte* payload, unsigned int length);

#endif
