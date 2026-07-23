/// FicTrac http://rjdmoore.net/fictrac/
/// \file       ArenaSource.h
/// \brief      LUCID GigE sources (Arena SDK).
/// \author     Isabel Lehenbauer
/// \copyright  CC BY-NC-SA 3.0

#if defined(ARENA)

#pragma once

#include "FrameSource.h"

// Include LUCID Arena SDK
#include "ArenaApi.h"

#include <string>

class ArenaSource : public FrameSource {
public:
    /// id may be a device serial number, an IP address (e.g. "169.254.1.1"),
    /// or a small numeric index into the enumerated device list.
    ArenaSource(std::string id);
    ~ArenaSource();

    double getFPS();
    bool setFPS(double fps);

    bool rewind() { return false; };
    bool grab(cv::Mat& frame);

private:
    Arena::ISystem* _pSystem = nullptr;
    Arena::IDevice* _pDevice = nullptr;
};

#endif // ARENA
