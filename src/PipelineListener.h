#pragma once

// Receives results from the pipeline. The methods are called from background threads, so an
// implementation must hand the data over to the UI thread itself (see App.cpp).
//
// Every call carries the id of the pipeline that produced it. When settings change, the app
// starts a new pipeline with a new id and ignores anything still arriving from the old one.

#include "Stabilizer.h"

#include <cstdint>
#include <string>

class PipelineListener {
  public:
    virtual ~PipelineListener() = default;

    // A status message such as "Downloading speech model… 42%". An empty message clears it.
    virtual void onStatus(int pipelineId, const std::string& message) = 0;

    // A new or updated caption line.
    virtual void onCaption(int pipelineId, const Caption& caption) = 0;

    // The accumulated translation for `captionId`. Chunks from one request share a number and
    // arrive in order. An update with a lower request number is stale.
    virtual void onTranslation(
        int pipelineId,
        uint64_t captionId,
        uint64_t requestNumber,
        const std::string& text
    ) = 0;
};
