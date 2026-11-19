#include "BufferToJsonWorker.h"
#include "HAL/PlatformProcess.h"
#include "LogManager.h"

BufferToJsonWorker::BufferToJsonWorker(SPSCBufferQueue& inBuffersFree, SPSCBufferQueue& inBuffersFull, uint32 inCacheSize) : buffersFree(inBuffersFree), buffersFull(inBuffersFull), reader(inBuffersFree, inBuffersFull), jsonWriter(inCacheSize)
{
    // For a clean shutdown (wait end of worker thread)
    bShutdownRequested = false;
    bFinished = false;
    somethingToDoEvent = FPlatformProcess::GetSynchEventFromPool(false);
}

BufferToJsonWorker::~BufferToJsonWorker()
{
    if (somethingToDoEvent)
    {
        FPlatformProcess::ReturnSynchEventToPool(somethingToDoEvent);
        somethingToDoEvent = nullptr;
    }
}

uint32 BufferToJsonWorker::Run()
{
    while (true)
    {
        while (!reader.IsEmpty())
        {
            WriteBufferToJSon();
        } 
        if (bShutdownRequested) {
			jsonWriter.Close(); // in case the file was not closed properly before shutdown
            break;
        }
        somethingToDoEvent->Wait();
    }

    if (jsonWriter.IsOpen())
    {
        jsonWriter.Write("]\n");
        jsonWriter.Close();
    }
    UE_LOG(LogManagerMsg, Display, TEXT("BufferToJsonWorker: all buffers written, terminating"));
    bFinished = true;
    return 0;
}

void BufferToJsonWorker::NotifySomethingToDo()
{
    somethingToDoEvent->Trigger();
}

void BufferToJsonWorker::RequestShutdown()
{
    bShutdownRequested = true;
    somethingToDoEvent->Trigger();
}

bool BufferToJsonWorker::IsFinished() const
{
    return bFinished;
}

bool BufferToJsonWorker::WriteBufferToJSon() {
    int finish = 0;

    while (!finish)
    {
        uint8 type;
        if (!reader.ReadByte(type)) return false;

        if (type == T_NEWLOGFILE)
        {
            const char* filePath;
            if (!reader.ReadString(filePath))
                return false;
            //UE_LOG(LogManagerMsg, Display, TEXT("WriteBufferToJSon: open file %s"), *FString(filePath));
            if (!jsonWriter.Open(FString(filePath)))
            {
                UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to open json file %s"), *FString(filePath));
                return false;
            }
            if (!jsonWriter.Write("[\n"))
                return false;
            startOfFile = true;
        }
        else if (type == T_CLOSELOGFILE)
        {
            if (jsonWriter.IsOpen())
            {
                if (!jsonWriter.Write("\n]\n"))
                    return false;
                jsonWriter.Close();
            }
        }
        else if (type == T_COMPOSED || type == T_ARRAY)
        {
            // if level is the zero level, we need to write a comma and newline before the next field
            if (sizeStack == 0 && !startOfFile) {
                if (!jsonWriter.WriteFormat(",\n")) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write ',' before next field"));
                    return false;
                }
            }
            else startOfFile = false;
            // read the number of sub-pairs for this composed data
            uint8 nb;
            if (!reader.ReadByte(nb)) {
                UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to read number of sub-pairs for type=%d"), type);
                return false;
            }
            // get the field name for this composed data
            const char* Key;
            if (!reader.ReadString(Key)) {
                UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to read key for type=%d"), type);
                return false;
            }
            // opening char
			char openingChar = (type == T_COMPOSED) ? '{' : '[';
			// if we are inside a composed data, we write the field name for the sub-pairs
            if (sizeStack > 0 && stackType[sizeStack - 1] == T_COMPOSED) {
                // if the field is anonymous in a T_COMPOSED, create a named field for the sub-pairs to avoid JSON parsing errors
                if (Key[0] == '\0') {
                    UE_LOG(LogManagerMsg, Warning, TEXT("WriteBufferToJSon: anonymous field in a T_COMPOSED, creating the name field_%d for the sub-pairs"), stack[sizeStack - 1]);
                    if (!jsonWriter.WriteFormat("\"field_%d\":%c", stack[sizeStack - 1], openingChar)) {
                        UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write key=field_%d for type=%d"), stack[sizeStack - 1], type);
                        return false;
                    }
                }
                // write the field name
                else if (!jsonWriter.WriteFormat("\"%s\":%c", Key, openingChar)) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write key=%s for type=%d"), *FString(Key), type);
                    return false;
                }
            }
            // if we are inside an array or at level 0, we don't write the field name for the sub-pairs
            else {
                if (!jsonWriter.WriteFormat("%c", openingChar)) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write '%c' for type=%d"), openingChar, type);
                    return false;
                }
            }
            // push the type T_COMPOSED or T_ARRAY and number of sub-pairs onto the stack
            if (nb != 0) {
                checkf(sizeStack < UE_ARRAY_COUNT(stack), TEXT("WriteBufferToJSon: nesting depth exceeded"));
                stackType[sizeStack] = type;
                stack[sizeStack++] = nb;
            }
            else {
                // if there are no sub-pairs, we need to close the composed data immediately
                char closingChar = (type == T_COMPOSED) ? '}' : ']';
                if (!jsonWriter.WriteFormat("%c", closingChar)) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write '%c' for type=%d"), closingChar, type);
                    return false;
                }
                // if there are no sub-pairs, we need to pop the stack and close any composed data that has been completed
                if (!UpdateStack()) return false;
                finish = (sizeStack == 0);
            }
        }
        // Handle other types (T_NUMBER, T_BOOLEAN, T_STRING) here
        else {
            const char* Key;
            // Read the field name
            if (!reader.ReadString(Key)) return false;
            // if we are inside a composed data, we write the field name for the sub-pairs
            if (sizeStack > 0 && stackType[sizeStack - 1] == T_COMPOSED) {
                // if the field is anonymous in a T_COMPOSED, create a named field for the sub-pairs to avoid JSON parsing errors
                if (Key[0] == '\0') {
                    UE_LOG(LogManagerMsg, Warning, TEXT("WriteBufferToJSon: anonymous field in a T_COMPOSED, creating the name field_%d for the sub-pairs"), stack[sizeStack - 1]);
                    if (!jsonWriter.WriteFormat("\"field_%d\":", stack[sizeStack - 1])) {
                        UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write key=field_%d for type=%d"), stack[sizeStack - 1], type);
                        return false;
                    }
                }
                // write the field name
				else if (!jsonWriter.WriteFormat("\"%s\":", Key)) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write key=%s for type=%d"), *FString(Key), type);
                    return false;
                }
            }
            // Read and write the field value
            const char* Value;
            switch (type)
            {
            case T_NUMBER:
            case T_BOOLEAN:
                if (!reader.ReadString(Value)) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to read value for key=%s type=%d"), *FString(Key), type);
                    return false;
                }
                if (!jsonWriter.Write(Value)) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write value=%s for key=%s type=%d"), *FString(Value), *FString(Key), type);
                    return false;
                }
                break;
            case T_STRING:
                if (!reader.ReadString(Value)) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to read value for key=%s type=%d"), *FString(Key), type);
                    return false;
                }
                if (!jsonWriter.WriteFormat("\"%s\"", Value)) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write value=%s for key=%s type=%d"), *FString(Value), *FString(Key), type);
                    return false;
                }
                break;
            default:
                UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: unexpected type=%d (T_NEWLOGFILE=%d, T_CLOSELOGFILE=%d, T_COMPOSED=%d, T_ARRAY=%d, T_NUMBER=%d, T_BOOLEAN=%d, T_STRING=%d)"), type, T_NEWLOGFILE, T_CLOSELOGFILE, T_COMPOSED, T_ARRAY, T_NUMBER, T_BOOLEAN, T_STRING);

                return false;
            }
            // After writing a field, we need to pop the stack and close any composed data that has been completed
            if (!UpdateStack()) return false;
            finish = (sizeStack == 0);
        }
    }
    return true;
}

bool BufferToJsonWorker::UpdateStack() {
    while (sizeStack > 0)
    {
        stack[sizeStack - 1]--;
        if (stack[sizeStack - 1] > 0) {
            if (!jsonWriter.Write(",")) {
                UE_LOG(LogManagerMsg, Error, TEXT("UpdateStack: failed to write ',' to separate data fields"));
                return false;
            }
            return true;
        }
        char closingChar = (stackType[sizeStack - 1] == T_COMPOSED) ? '}' : ']';
        if (!jsonWriter.WriteFormat("%c", closingChar)) {
            UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write '%c' for type=%d"), closingChar, stackType[sizeStack - 1]);
            return false;
        }
        sizeStack--;
    }
    return true;
}