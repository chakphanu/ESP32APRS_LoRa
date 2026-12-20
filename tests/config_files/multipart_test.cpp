#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstdio>

struct MockList
{
    void free() {}
};

struct MockFile
{
    explicit operator bool() const { return false; }
    void close() {}
};

struct MockResponse {};

struct AsyncWebServerRequest
{
    MockList _headers, _params, _pathParams, _interestingHeaders;
    MockResponse *_response = nullptr;
    void *_tempObject = nullptr;
    MockFile _tempFile;
    uint8_t *_itemBuffer = nullptr;
    ~AsyncWebServerRequest();
    void finishBoundary()
    {
        #include "boundary.inc"
    }
};

static void *trackedBuffer = nullptr;
static unsigned released = 0;
extern "C" void __real_free(void *);
extern "C" void __wrap_free(void *ptr)
{
    if (ptr && ptr == trackedBuffer)
    {
        assert(released == 0);
        ++released;
    }
    __real_free(ptr);
}

#include "destructor.inc"

static void allocateMultipartBuffer(AsyncWebServerRequest &request)
{
    request._itemBuffer = static_cast<uint8_t *>(std::malloc(1460));
    assert(request._itemBuffer);
    trackedBuffer = request._itemBuffer;
    released = 0;
}

int main()
{
    {
        AsyncWebServerRequest interrupted;
        allocateMultipartBuffer(interrupted);
    }
    assert(released == 1);
    trackedBuffer = nullptr;

    {
        AsyncWebServerRequest complete;
        allocateMultipartBuffer(complete);
        complete.finishBoundary();
        assert(complete._itemBuffer == nullptr);
        assert(released == 1);
    }
    assert(released == 1);
    trackedBuffer = nullptr;

    {
        AsyncWebServerRequest noFile;
        released = 0;
    }
    assert(released == 0);
    std::puts("Multipart buffer lifecycle passed");
}
