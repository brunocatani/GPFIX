function(gpfix_verify_focus_shadow_capture
    capture_header capture_source probe_source)
  foreach(source_path IN ITEMS
      "${capture_header}" "${capture_source}" "${probe_source}")
    if(NOT EXISTS "${source_path}")
      message(FATAL_ERROR
        "Focus-shadow capture source is missing: ${source_path}")
    endif()
  endforeach()

  file(READ "${capture_header}" header_text)
  foreach(required_text IN ITEMS
      "19504"
      "0xF4EBA56324D74051ull"
      "0x6C19C7D4u"
      "0xFF8FE5A6u"
      "0x94E7B9E2u"
      "0xC02418F2u"
      "isStockFocusShadowPixel"
      "kFocusShadowDFLightRegisterCount = 46"
      "kFocusShadowCameraRegisterCount = 85"
      "kFocusShadowCaptureFrameCount = 12"
      "kFocusShadowArraySliceCount = 4"
      "kFocusShadowTaskTargetPathCount = 24"
      "kFocusShadowTaskRenderTargetCount = 4"
      "FocusShadowResourceBinding"
      "FocusShadowDepthTarget"
      "FocusShadowDepthSlice"
      "FocusShadowTaskKind"
      "FocusShadowTaskView"
      "FocusShadowTaskTargetPath"
      "shadowMapMode1E"
      "firstTaskOwner"
      "lastTaskOwner"
      "focusMapPublishCalls"
      "FocusShadowProducerSnapshot"
      "primaryAccumulator"
      "secondaryAccumulator"
      "installFocusShadowCaptureHooks"
      "observeFocusShadowRenderTargets"
      "observeFocusShadowDepthDraw"
      "executionOrdinal"
      "FocusShadowDrawForm"
      "FocusShadowDrawCall"
      "FocusShadowVertexShaderBinding"
      "focusShadowCaptureNeedsDrawContract")
    string(FIND "${header_text}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Focus-shadow capture identity regression: '${required_text}' is absent")
    endif()
  endforeach()

  file(READ "${capture_source}" capture_text)
  foreach(required_text IN ITEMS
      "D3D11_DEVICE_CONTEXT_IMMEDIATE"
      "D3D11_USAGE_STAGING"
      "D3D11_CPU_ACCESS_READ"
      "D3D11_MAP_FLAG_DO_NOT_WAIT"
      "description.ByteWidth >= requiredBytes"
      "PSGetConstantBuffers"
      "PSGetShaderResources"
      "kSceneDepthResourceSlot = 3"
      "kShadowMapResourceSlot = 5"
      "kAlternateShadowMapResourceSlot = 4"
      "identifyShadowMap"
      "identifyShadowTexture"
      "latestDepthSlicesByResource"
      "currentFocusShadowProducerId"
      "producerAtLastDraw"
      "pendingFocusTasks"
      "activeFocusTask"
      "recordFocusTaskTargets"
      "recordFocusTaskDraw"
      "describeTaskDepthTarget"
      "describeTaskRenderTarget"
      "DXGI_FORMAT_R24G8_TYPELESS"
      "DXGI_FORMAT_R16_TYPELESS"
      "D3D11_DSV_DIMENSION_TEXTURE2D"
      "D3D11_DSV_DIMENSION_TEXTURE2DARRAY"
      "D3D11_SRV_DIMENSION_TEXTURE2DARRAY"
      "kFocusShadowProducerRva = 0x29126C0"
      "kFocusShadowProducerEntry"
      "hookFocusShadowProducer"
      "kFocusShadowQueueRva = 0x28BC4B0"
      "kFocusShadowTaskPrepareRva = 0x28AAC40"
      "kFocusShadowTaskExecuteRva = 0x28CB530"
      "kFocusShadowTaskPrepareEntry[0] == 0x40"
      "kFocusShadowTaskPrepareEntry[1] == 0x53"
      "kFocusShadowTaskExecuteEntry[0] == 0x40"
      "kFocusShadowTaskExecuteEntry[1] == 0x53"
      "kFocusShadowMapTaskExecuteRva = 0x28CB6C0"
      "kFocusShadowMapPublishRva = 0x2912500"
      "kFocusShadowMapPublishEntry[0] == 0x48"
      "kFocusShadowMapPublishEntry[5] == 0x57"
      "kFocusShadowMapTaskExecuteEntry[0] == 0x40"
      "kFocusShadowMapTaskExecuteEntry[1] == 0x53"
      "kFocusShadowSetQueueReturnRva = 0x28480E9"
      "kFocusShadowClearQueueReturnRva = 0x284810B"
      "kRenderBatchDescriptorOffset = 0x480"
      "kRenderPassFlagsOffset = 0x48"
      "hookFocusShadowQueue"
      "hookFocusShadowTaskPrepare"
      "hookFocusShadowTaskExecute"
      "hookFocusShadowMapTaskExecute"
      "hookFocusShadowMapPublish"
      "std::array<void*, 6> focusShadowHookTargets"
      "std::array<void*, 6> trampolines"
      "currentFocusShadowEntry"
      "shadowEntry == currentFocusShadowEntry.load("
      "takePendingFocusTask(taskOwner, true, candidate)"
      "takePendingFocusTask(task, false, candidate)"
      "shadowMapTasksExecuted"
      "candidate.depthTarget.width != 8192"
      "candidate.depthTarget.height != 8192"
      "candidate.depthTarget.resourceArraySize != 4"
      "NativeEntryIdentity"
      "inspectNativeEntry"
      "Focus-shadow native entry {} RVA 0x{:X}"
      "Focus-shadow native hook creation failed for {} RVA 0x{:X}"
      "Focus-shadow native hook activation failed: queueIndex={}"
      "currentCamera + 0xA0"
      "shadowEntry + 0x1F8"
      "shadowEntry + 0x198"
      "shadowRecord + 0x40"
      "shadowRecord + 0x50"
      "shadowRecord + 0x58"
      "focusLight + 0xBC"
      "shadowCamera + 0x60"
      "MH_CreateHook"
      "MH_QueueEnableHook"
      "MH_ApplyQueued"
      "CopyResource"
      "CapturePhase::copyIssued"
      "CapturePhase::cooldown"
      "kExecutionsBetweenFrames = 12"
      "CapturePhase::complete")
    string(FIND "${capture_text}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Focus-shadow asynchronous capture regression: '${required_text}' is absent")
    endif()
  endforeach()

  file(READ "${probe_source}" probe_text)
  foreach(required_text IN ITEMS
      "diagnostics::isStockFocusShadowPixel(record->identity)"
      "diagnostics::advanceFocusShadowCapture("
      "diagnostics::ShaderStage::vertex"
      "context->VSGetShader("
      "diagnostics::installFocusShadowCaptureHooks()"
      "diagnostics::focusShadowCaptureSnapshot()"
      "Focus-shadow temporal capture"
      "Focus-shadow exact-task target path {} kind={}"
      "shadow-map-mode-1e"
      "mapTasksExecuted={}"
      "mapPublishCalls={}"
      "Focus-shadow frame {} draw form={}"
      "Focus-shadow frame {} execution={} layer={} t5="
      "Focus-shadow frame {} t3=[srv={}"
      "Focus-shadow frame {} recentDepth sequence={}"
      "Focus-shadow frame {} sourceDepth sequence={}"
      "Focus-shadow frame {} sliceEpochs currentProducer={}"
      "Focus-shadow frame {} producer available={}"
      "Focus-shadow frame {} producer identity entry=0x{:X}"
      "Focus-shadow frame {} producer shadowCamera="
      "Focus-shadow frame {} valid={} light eye0"
      "Focus-shadow frame {} parameters r0="
      "Focus-shadow frame {} viewRotation"
      "Focus-shadow frame {} eyeOrigins"
      "Focus-shadow frame {} regularReconstruction eye0="
      "Focus-shadow frame {} regularReconstruction eye1=")
    string(FIND "${probe_text}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Focus-shadow render-boundary regression: '${required_text}' is absent")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "patchStockFocusShadowSharedLightProjection"
      "sharedLightProjection"
      "selectFocusShadowPixelShader"
      "alternateShadowMapResource"
      "selectFocusShadowLayerPixelShader"
      "focusShadowLayerReplacement")
    string(FIND "${probe_text}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Disproved focus-shadow replacement remains in the render path: '${forbidden_text}'")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "RtlCaptureStackBackTrace"
      "recordSubmissionPath"
      "FocusShadowSubmissionKind"
      "submissionQpcFrequency")
    string(FIND "${capture_text}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Superseded broad focus-shadow trace remains: '${forbidden_text}'")
    endif()
  endforeach()
endfunction()

if(DEFINED FOCUS_SHADOW_CAPTURE_HEADER AND
    DEFINED FOCUS_SHADOW_CAPTURE_SOURCE AND
    DEFINED PROBE_SOURCE)
  gpfix_verify_focus_shadow_capture(
    "${FOCUS_SHADOW_CAPTURE_HEADER}"
    "${FOCUS_SHADOW_CAPTURE_SOURCE}"
    "${PROBE_SOURCE}")
endif()
