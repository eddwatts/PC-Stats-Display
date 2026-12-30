#pragma once
inline struct MDNSMock{bool begin(const char*){return true;}void end(){}void addService(const char*,const char*,int){}}MDNS;
