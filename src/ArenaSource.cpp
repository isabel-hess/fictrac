/// FicTrac http://rjdmoore.net/fictrac/
/// \file       ArenaSource.cpp
/// \brief      LUCID GigE sources (Arena SDK).
/// \author     Isabel Lehenbauer
/// \copyright  CC BY-NC-SA 3.0

#if defined(ARENA)

#include "ArenaSource.h"

#include "Logger.h"
#include "timing.h"

#include <algorithm>
#include <vector>

using cv::Mat;

// Timeout (ms) for device enumeration. GigE discovery is a broadcast+reply
// round trip, so allow a little slack.
#define ARENA_ENUM_TIMEOUT 200

// Convert an Arena device image to this OpenCV-friendly pixel format. BGR8
// gives a packed 3-channel buffer that maps directly onto CV_8UC3, and the
// converter expands mono sensors to 3 channels for free (matching the
// behaviour of the Spinnaker/Pylon backends).
#define ARENA_PIXEL_FORMAT BGR8

ArenaSource::ArenaSource(std::string id)
{
    try {
        // Open the Arena system and enumerate devices.
        _pSystem = Arena::OpenSystem();
        _pSystem->UpdateDevices(ARENA_ENUM_TIMEOUT);
        std::vector<Arena::DeviceInfo> deviceInfos = _pSystem->GetDevices();

        if (deviceInfos.empty()) {
            LOG_ERR("Error! Could not find any connected LUCID cameras!");
            return;
        }
        LOG_DBG("Found %zu LUCID camera(s). Looking for '%s'..", deviceInfos.size(), id.c_str());

        // Select the requested device. A GigE camera is identified by serial
        // number or IP address; fall back to a numeric index into the
        // enumerated list (so a config with src_fn=0 still works).
        int sel = -1;
        for (size_t i = 0; i < deviceInfos.size(); i++) {
            std::string serial = deviceInfos[i].SerialNumber().c_str();
            std::string ip = deviceInfos[i].IpAddressStr().c_str();
            LOG_DBG("  [%zu] %s  serial=%s  ip=%s", i,
                deviceInfos[i].ModelName().c_str(), serial.c_str(), ip.c_str());
            if (id == serial || id == ip) {
                sel = static_cast<int>(i);
                break;
            }
        }
        if (sel < 0) {
            // try interpreting id as a numeric index
            try {
                size_t idx = std::stoul(id);
                if (idx < deviceInfos.size()) { sel = static_cast<int>(idx); }
            }
            catch (...) { /* not a number - handled below */ }
        }
        if (sel < 0) {
            LOG_ERR("Error! Could not find a LUCID camera matching '%s' (serial, IP, or index)!", id.c_str());
            return;
        }

        LOG("Opening LUCID camera: %s (serial %s, ip %s) using Arena SDK",
            deviceInfos[sel].ModelName().c_str(),
            deviceInfos[sel].SerialNumber().c_str(),
            deviceInfos[sel].IpAddressStr().c_str());

        _pDevice = _pSystem->CreateDevice(deviceInfos[sel]);

        // Configure acquisition and (GigE-critical) stream nodes before
        // starting the stream.
        Arena::SetNodeValue<GenICam::gcstring>(_pDevice->GetNodeMap(), "AcquisitionMode", "Continuous");

        // NewestOnly keeps latency low for closed-loop use: stale frames are
        // dropped rather than queued.
        Arena::SetNodeValue<GenICam::gcstring>(_pDevice->GetTLStreamNodeMap(), "StreamBufferHandlingMode", "NewestOnly");
        // Negotiate the largest packet size the link allows (needs jumbo
        // frames enabled on the NIC to be effective).
        Arena::SetNodeValue<bool>(_pDevice->GetTLStreamNodeMap(), "StreamAutoNegotiatePacketSize", true);
        // Request resends of dropped packets so incomplete images are rarer.
        Arena::SetNodeValue<bool>(_pDevice->GetTLStreamNodeMap(), "StreamPacketResendEnable", true);

        // Read frame geometry (needed to size the output cv::Mat) and fps.
        _width = static_cast<int>(Arena::GetNodeValue<int64_t>(_pDevice->GetNodeMap(), "Width"));
        _height = static_cast<int>(Arena::GetNodeValue<int64_t>(_pDevice->GetNodeMap(), "Height"));
        _fps = getFPS();

        _pDevice->StartStream();

        LOG("LUCID camera initialised (%dx%d @ %.3f fps)!", _width, _height, _fps);

        _open = true;
        _live = true;
    }
    catch (GenICam::GenericException& e) {
        LOG_ERR("Error opening capture device! Error was: %s", e.what());
    }
    catch (...) {
        LOG_ERR("Error opening capture device!");
    }
}

ArenaSource::~ArenaSource()
{
    if (_open) {
        try {
            _pDevice->StopStream();
        }
        catch (GenICam::GenericException& e) {
            LOG_ERR("Error stopping stream! Error was: %s", e.what());
        }
        catch (...) {
            LOG_ERR("Error stopping stream!");
        }
        _open = false;
    }

    try {
        if (_pSystem && _pDevice) {
            _pSystem->DestroyDevice(_pDevice);
        }
        if (_pSystem) {
            Arena::CloseSystem(_pSystem);
        }
    }
    catch (...) {
        LOG_ERR("Error closing capture device!");
    }
    _pDevice = nullptr;
    _pSystem = nullptr;
}

double ArenaSource::getFPS()
{
    double fps = _fps;
    if (_pDevice) {
        try {
            fps = Arena::GetNodeValue<double>(_pDevice->GetNodeMap(), "AcquisitionFrameRate");
        }
        catch (GenICam::GenericException& e) {
            LOG_ERR("Error retrieving camera frame rate! Error was: %s", e.what());
        }
        catch (...) {
            LOG_ERR("Error retrieving camera frame rate!");
        }
    }
    return fps;
}

bool ArenaSource::setFPS(double fps)
{
    bool ret = false;
    if (_open && (fps > 0)) {
        try {
            Arena::SetNodeValue<bool>(_pDevice->GetNodeMap(), "AcquisitionFrameRateEnable", true);
            Arena::SetNodeValue<double>(_pDevice->GetNodeMap(), "AcquisitionFrameRate", fps);
            ret = true;
        }
        catch (GenICam::GenericException& e) {
            LOG_ERR("Error setting frame rate! Error was: %s", e.what());
        }
        catch (...) {
            LOG_ERR("Error setting frame rate!");
        }
        _fps = getFPS();
        LOG("Device frame rate is now %.2f", _fps);
    }
    return ret;
}

bool ArenaSource::grab(cv::Mat& frame)
{
    if (!_open) { return false; }

    // Set capture timeout to at least 1000 ms.
    long int timeout = _fps > 0 ? std::max(static_cast<long int>(1000), static_cast<long int>(1000. / _fps)) : 1000;

    Arena::IImage* pImage = nullptr;
    try {
        pImage = _pDevice->GetImage(timeout);
        double ts = ts_ms();    // backup, in case the device timestamp is junk
        _ms_since_midnight = ms_since_midnight();
        // GetTimestampNs() is nanoseconds; FrameSource uses milliseconds.
        _timestamp = static_cast<double>(pImage->GetTimestampNs()) / 1e6;
        LOG_DBG("Frame captured %zux%zu @ %f (t_sys: %f ms, t_day: %f ms)",
            pImage->GetWidth(), pImage->GetHeight(), _timestamp, ts, _ms_since_midnight);
        if (_timestamp <= 0) {
            _timestamp = ts;
        }

        // GigE packets can be lost; drop incomplete frames.
        if (pImage->IsIncomplete()) {
            LOG_ERR("Error! Image capture incomplete!");
            _pDevice->RequeueBuffer(pImage);
            return false;
        }
    }
    catch (GenICam::GenericException& e) {
        LOG_ERR("Error grabbing frame! Error was: %s", e.what());
        if (pImage) { _pDevice->RequeueBuffer(pImage); }
        return false;
    }
    catch (...) {
        LOG_ERR("Error grabbing frame!");
        if (pImage) { _pDevice->RequeueBuffer(pImage); }
        return false;
    }

    try {
        // Convert to BGR8 (allocates a new image from the image factory).
        Arena::IImage* pConverted = Arena::ImageFactory::Convert(pImage, ARENA_PIXEL_FORMAT);

        Mat tmp(_height, _width, CV_8UC3, (void*)pConverted->GetData());
        tmp.copyTo(frame);

        // Image-factory images must be destroyed; device buffers must be
        // requeued. Failing to do either leaks memory / starves the stream.
        Arena::ImageFactory::Destroy(pConverted);
        _pDevice->RequeueBuffer(pImage);

        return true;
    }
    catch (GenICam::GenericException& e) {
        LOG_ERR("Error converting frame! Error was: %s", e.what());
        _pDevice->RequeueBuffer(pImage);
        return false;
    }
    catch (...) {
        LOG_ERR("Error converting frame!");
        _pDevice->RequeueBuffer(pImage);
        return false;
    }
}

#endif // ARENA
