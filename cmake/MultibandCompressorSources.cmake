# The Multiband Compressor: its three-way crossover, per-band gain law and band meters. Part of Core; its own list so
# the root file stays under the line cap.
target_sources(Core PRIVATE
    Source/Modules/BandMeterSource.h
    Source/Modules/FX/MultibandCompressorModule.h
    Source/Modules/FX/MultibandCompressor/MultibandCrossover.h
    Source/Modules/FX/MultibandCompressor/MultibandCompressorModule.cpp
    Source/Modules/FX/MultibandCompressor/MultibandCompressorProcess.cpp
)
