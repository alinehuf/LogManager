#pragma once

#include "CoreMinimal.h"
#include "BufferToJsonWorker.h"
#include "LogManagerConstants.h"
#include "SPSCBufferQueue.h"

class LogManager
{
public:
    bool Init(const LogManagerConstants::LogBufferConfig& Config);
    ~LogManager();

    long long GetNextID(long long OriginalId);

    bool RequestShutdown();
    bool IsShutdownFinished() const;

    bool OpenNewJsonFile(const FString& filepath);
    bool CloseJSonFile();

    //bool NewJSonEvent(const char* e, float gameTime, signed long long unixTimeSeconds, int unixTimeMilliseconds, signed long long frameCount, unsigned int nbDatas);
    //bool NewJsonConfigData(unsigned int nbDatas);

    bool AddStringData(const char* value, const char* key = "");
    bool AddIntData(int value, const char* key = "");
    bool AddFloatData(float value, const char* key = "");
    bool AddBoolData(bool value, const char* key = "");
    bool AddUIntData(unsigned int value, const char* key = "");
    bool AddLongLongData(signed long long value, const char* key = "");
    bool AddULongLongData(unsigned long long value, const char* key = "");
    bool AddComposedData(unsigned int nbSubPairs, const char* key = "");
    bool AddArrayData(unsigned int nbSubPairs, const char* key = "");

private:
	// helper function
    bool SafeSnprintfAppend(const char* what, const char* format, ...);
    bool GetNewBuffer();

	// worker and thread (FRunnable and FRunnableThread)
    TUniquePtr<BufferToJsonWorker> worker;
    TUniquePtr<FRunnableThread> thread;

    // buffers
	TUniquePtr<BufferPool> bufferPool;       // pre-allocated buffers
    TUniquePtr<SPSCBufferQueue> buffersFree; // for availlable pre-allocated buffers
    TUniquePtr<SPSCBufferQueue> buffersFull; // for filled buffers
	LogBuffer* currentBuffer = nullptr; // buffer currently being written to
};