#!/usr/bin/env python3
"""Build an isolated translated DSP probe with local Xcode/GCC tools."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys


def build(output, compiler=None, kind='planar-sum'):
    root = Path(__file__).resolve().parents[1]
    if compiler is None:
        if sys.platform == 'darwin':
            compiler = subprocess.check_output(['xcrun', '--find', 'clang++'], text=True).strip()
        else:
            compiler = shutil.which('c++')
    if not compiler:
        raise RuntimeError('A local C++ compiler is required')
    version = subprocess.check_output([compiler, '--version'], text=True)
    flags = ['-std=c++17', '-O2', '-fno-fast-math', '-ffp-contract=off']
    flags += ['-fno-vectorize', '-fno-slp-vectorize'] if 'clang' in version.lower() else ['-fno-tree-vectorize']
    output = output.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    source_kind = 'classic-render' if kind in ('queued-classic-render', 'cached-classic-render', 'disk-classic-render', 'restarted-classic-render', 'notified-classic-render', 'file-client-classic-render', 'mapped-classic-render', 'worker-classic-render') else kind
    sources = {'render-worker-runtime': ('src/OriginalRenderJobController.cpp', 'src/OriginalMappingSampleBinding.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalVoiceChunk.cpp', 'src/OriginalNotifications.cpp', 'src/OriginalThreadRegistry.cpp', 'src/OriginalRenderWorkerLoop.cpp', 'src/NotificationThreads.cpp', 'src/RenderWorkers.cpp', 'tests/RenderWorkerRuntimeProbe.cpp'),
               'thread-worker-policy': ('src/OriginalThreadRegistry.cpp','src/OriginalRenderWorkerLoop.cpp','tests/ThreadWorkerPolicyProbe.cpp'),
               'mapping-file-runtime': ('src/OriginalStateArchive.cpp', 'src/OriginalKeyedState.cpp', 'src/OriginalProgramState.cpp', 'src/OriginalProgramVoice.cpp', 'src/OriginalProgramVoiceRender.cpp', 'src/OriginalProgramVoiceFilter.cpp', 'src/OriginalVoiceChunk.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalSampleFormat.cpp', 'src/MappingFileRuntime.cpp', 'src/OriginalMappingFileClients.cpp', 'src/CachedSampleFile.cpp', 'src/OriginalFileClients.cpp', 'src/OriginalCacheLifecycle.cpp', 'src/OriginalCacheRefill.cpp', 'src/OriginalBufferedPcm.cpp', 'src/OriginalMappingSampleBinding.cpp', 'src/OriginalWaveFile.cpp', 'src/OriginalWaveWriter.cpp', 'src/OriginalWave.cpp', 'tests/MappingFileRuntimeProbe.cpp'),
               'mapping-voice': ('src/OriginalStateArchive.cpp', 'src/OriginalKeyedState.cpp', 'src/OriginalProgramState.cpp', 'src/OriginalProgramVoice.cpp', 'src/OriginalProgramVoiceRender.cpp', 'src/OriginalProgramVoiceFilter.cpp', 'src/OriginalVoiceChunk.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalSampleFormat.cpp', 'src/MappingFileRuntime.cpp', 'src/OriginalMappingFileClients.cpp', 'src/CachedSampleFile.cpp', 'src/OriginalFileClients.cpp', 'src/OriginalCacheLifecycle.cpp', 'src/OriginalCacheRefill.cpp', 'src/OriginalBufferedPcm.cpp', 'src/OriginalMappingSampleBinding.cpp', 'tests/MappingVoiceProbe.cpp'),
               'mapping-file-clients': ('src/OriginalMappingFileClients.cpp', 'tests/MappingFileClientProbe.cpp'),
               'file-clients': ('src/OriginalFileClients.cpp', 'src/OriginalCacheLifecycle.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalBufferedPcm.cpp', 'src/OriginalSampleFormat.cpp', 'tests/FileClientProbe.cpp'),
               'cached-file': ('src/CachedSampleFile.cpp', 'src/OriginalFileClients.cpp', 'src/OriginalCacheLifecycle.cpp', 'src/OriginalCacheRefill.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalBufferedPcm.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalWaveFile.cpp', 'src/OriginalWaveWriter.cpp', 'src/OriginalWave.cpp', 'tests/CachedFileProbe.cpp'),
               'notification-threads': ('src/OriginalNotifications.cpp', 'tests/NotificationThreadProbe.cpp'),
               'notifications': ('src/OriginalNotifications.cpp', 'tests/NotificationProbe.cpp'),
               'wave-cache-restart': ('src/OriginalRenderCacheDirectory.cpp', 'src/OriginalWaveFile.cpp', 'src/OriginalWaveWriter.cpp', 'src/OriginalWave.cpp', 'src/OriginalBufferedPcm.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalRenderCache.cpp', 'tests/WaveCacheRestartProbe.cpp'),
               'cache-directory': ('src/OriginalRenderCacheDirectory.cpp', 'src/OriginalRenderCache.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalSampleFormat.cpp', 'tests/RenderCacheDirectoryProbe.cpp'),
               'wave-file': ('src/OriginalWaveFile.cpp', 'src/OriginalWaveWriter.cpp', 'src/OriginalWave.cpp', 'src/OriginalBufferedPcm.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalRenderCache.cpp', 'tests/WaveFileProbe.cpp'),
               'wave-writer': ('src/OriginalWaveWriter.cpp', 'src/OriginalSampleFormat.cpp', 'tests/WaveWriterProbe.cpp'),
               'render-cache': ('src/OriginalRenderCache.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalVoiceChunk.cpp', 'tests/RenderCacheProbe.cpp'),
               'render-jobs': ('src/OriginalRenderJobController.cpp', 'src/OriginalMappingSampleBinding.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalVoiceChunk.cpp', 'tests/RenderJobControllerProbe.cpp'),
               'mapping-sample': ('src/OriginalMappingSampleBinding.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalVoiceChunk.cpp', 'tests/MappingSampleBindingProbe.cpp'),
               'render-cache-key': ('src/OriginalRenderCacheKey.cpp', 'tests/RenderCacheKeyProbe.cpp'),
               'elastic-stream': ('src/OriginalElasticFft.cpp', 'src/OriginalElasticFrames.cpp', 'src/OriginalElasticSpectral.cpp', 'src/OriginalElasticResampler.cpp', 'src/OriginalElasticStream.cpp', 'tests/ElasticStreamProbe.cpp'),
               'elastic-spectral': ('src/OriginalElasticFft.cpp', 'src/OriginalElasticFrames.cpp', 'src/OriginalElasticSpectral.cpp', 'tests/ElasticSpectralProbe.cpp'),
               'elastic-frames': ('src/OriginalElasticFft.cpp', 'src/OriginalElasticFrames.cpp', 'tests/ElasticFramesProbe.cpp'),
               'elastic-fft': ('src/OriginalElasticFft.cpp', 'tests/ElasticFftProbe.cpp'),
               'elastic-resampler': ('src/OriginalElasticResampler.cpp', 'tests/ElasticResamplerProbe.cpp'),
               'planar-sum': ('src/OriginalPlanarSum.cpp', 'tests/PlanarSumProbe.cpp'),
               'voice-chunk': ('src/OriginalVoiceChunk.cpp', 'tests/VoiceChunkProbe.cpp'),
               'sample-format': ('src/OriginalSampleFormat.cpp', 'tests/SampleFormatProbe.cpp'),
               'buffered-pcm': ('src/OriginalSampleFormat.cpp', 'src/OriginalBufferedPcm.cpp', 'tests/BufferedPcmProbe.cpp'),
               'sample-cache': ('src/OriginalSampleCache.cpp', 'tests/SampleCacheProbe.cpp'),
               'sample-file': ('src/OriginalSampleCache.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalBufferedPcm.cpp', 'src/OriginalVoiceChunk.cpp', 'tests/SampleFileProbe.cpp'),
               'cache-refill': ('src/OriginalSampleCache.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalCacheRefill.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalBufferedPcm.cpp', 'src/OriginalVoiceChunk.cpp', 'tests/CacheRefillProbe.cpp'),
               'cache-lifecycle': ('src/OriginalCacheLifecycle.cpp', 'src/OriginalSampleFormat.cpp', 'tests/CacheLifecycleProbe.cpp'),
               'timer': ('src/OriginalTimer.cpp', 'tests/TimerProbe.cpp'),
               'wave': ('src/OriginalWave.cpp', 'src/OriginalWaveChunks.cpp', 'src/OriginalWaveAdpcm.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalBufferedPcm.cpp', 'tests/WaveProbe.cpp'),
               'wave-chunks': ('src/OriginalWaveChunks.cpp', 'tests/WaveChunksProbe.cpp'),
               'wave-adpcm': ('src/OriginalWaveAdpcm.cpp', 'src/OriginalWave.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalBufferedPcm.cpp', 'tests/WaveAdpcmProbe.cpp'),
               'file-open': ('src/OriginalFileOpen.cpp', 'src/OriginalCacheLifecycle.cpp', 'src/OriginalWave.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalBufferedPcm.cpp', 'tests/FileOpenProbe.cpp'),
               'file-pipeline': ('src/OriginalFileOpen.cpp', 'src/OriginalCacheLifecycle.cpp', 'src/OriginalCacheRefill.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalVoiceChunk.cpp', 'src/OriginalWave.cpp', 'src/OriginalWaveChunks.cpp', 'src/OriginalWaveAdpcm.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalBufferedPcm.cpp', 'tests/FilePipelineProbe.cpp'),
               'file-archive': ('src/OriginalFileArchive.cpp', 'tests/FileArchiveProbe.cpp'),
               'archive-wave': ('src/OriginalFileArchive.cpp', 'src/OriginalWave.cpp', 'src/OriginalWaveChunks.cpp', 'src/OriginalWaveAdpcm.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalBufferedPcm.cpp', 'tests/ArchiveWaveProbe.cpp'),
               'byte-file': ('src/OriginalByteFile.cpp', 'tests/ByteFileProbe.cpp'),
               'archive-names': ('src/OriginalArchiveLookup.cpp', 'src/OriginalByteFile.cpp', 'src/OriginalFileArchive.cpp', 'tests/ArchiveNameProbe.cpp'),
               'named-archive-wave': ('src/OriginalArchiveLookup.cpp', 'src/OriginalByteFile.cpp', 'src/OriginalFileArchive.cpp', 'src/OriginalWave.cpp', 'src/OriginalWaveChunks.cpp', 'src/OriginalWaveAdpcm.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalBufferedPcm.cpp', 'tests/NamedArchiveWaveProbe.cpp'),
               'soundbank': ('src/OriginalSoundbank.cpp', 'tests/SoundbankProbe.cpp'),
               'property-list': ('src/OriginalPropertyList.cpp', 'src/OriginalPropertyListXml.cpp', 'third_party/tinyxml2/tinyxml2.cpp', 'src/OriginalArchivePropertyList.cpp', 'src/OriginalArchiveOpen.cpp', 'src/OriginalArchiveLookup.cpp', 'src/OriginalByteFile.cpp', 'src/OriginalFileArchive.cpp', 'tests/PropertyListProbe.cpp'),
               'soundbank-archive': ('src/OriginalSoundbank.cpp', 'src/OriginalSoundbankArchive.cpp', 'src/OriginalPropertyList.cpp', 'src/OriginalPropertyListXml.cpp', 'third_party/tinyxml2/tinyxml2.cpp', 'src/OriginalArchivePropertyList.cpp', 'src/OriginalArchiveOpen.cpp', 'src/OriginalArchiveLookup.cpp', 'src/OriginalByteFile.cpp', 'src/OriginalFileArchive.cpp', 'tests/SoundbankArchiveProbe.cpp'),
               'program-voice': ('src/OriginalStateArchive.cpp', 'src/OriginalKeyedState.cpp', 'src/OriginalProgramState.cpp', 'src/OriginalProgramVoice.cpp', 'src/OriginalVoiceChunk.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalSampleFormat.cpp', 'tests/ProgramVoiceProbe.cpp'),
               'program-voice-render': ('src/OriginalStateArchive.cpp', 'src/OriginalKeyedState.cpp', 'src/OriginalProgramState.cpp', 'src/OriginalProgramVoice.cpp', 'src/OriginalProgramVoiceRender.cpp', 'src/OriginalProgramVoiceFilter.cpp', 'src/OriginalVoiceChunk.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalSampleFormat.cpp', 'tests/ProgramVoiceRenderProbe.cpp'),
               'program-voice-lifecycle': ('src/OriginalStateArchive.cpp', 'src/OriginalKeyedState.cpp', 'src/OriginalProgramState.cpp', 'src/OriginalProgramVoice.cpp', 'src/OriginalProgramVoiceRender.cpp', 'src/OriginalProgramVoiceFilter.cpp', 'src/OriginalVoiceChunk.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalSampleFormat.cpp', 'tests/ProgramVoiceLifecycleProbe.cpp'),
               'classic-render': ('src/OriginalStateArchive.cpp', 'src/OriginalKeyedState.cpp', 'src/OriginalProgramState.cpp', 'src/OriginalProgramVoice.cpp', 'src/OriginalProgramVoiceRender.cpp', 'src/OriginalProgramVoiceFilter.cpp', 'src/OriginalVoiceChunk.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalProgramSampleTransform.cpp', 'src/OriginalProgramSampleRender.cpp', 'src/OriginalElasticFft.cpp', 'src/OriginalElasticFrames.cpp', 'src/OriginalElasticSpectral.cpp', 'src/OriginalElasticResampler.cpp', 'src/OriginalElasticStream.cpp', 'src/OriginalClassicSampleProcessor.cpp', 'tests/ProgramClassicRenderProbe.cpp'),
               'sample-render': ('src/OriginalStateArchive.cpp', 'src/OriginalKeyedState.cpp', 'src/OriginalProgramState.cpp', 'src/OriginalProgramVoice.cpp', 'src/OriginalProgramVoiceRender.cpp', 'src/OriginalProgramVoiceFilter.cpp', 'src/OriginalVoiceChunk.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalProgramSampleTransform.cpp', 'src/OriginalProgramSampleRender.cpp', 'tests/ProgramSampleRenderProbe.cpp'),
               'program-voice-filter': ('src/OriginalStateArchive.cpp', 'src/OriginalKeyedState.cpp', 'src/OriginalProgramState.cpp', 'src/OriginalProgramVoice.cpp', 'src/OriginalProgramVoiceRender.cpp', 'src/OriginalProgramVoiceFilter.cpp', 'src/OriginalVoiceChunk.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalSampleFormat.cpp', 'tests/ProgramVoiceFilterProbe.cpp'),
               'program-samples': ('src/OriginalProgramSamples.cpp', 'src/OriginalRenderCacheKey.cpp', 'src/OriginalProgramSampleTransform.cpp', 'src/OriginalSampleFile.cpp', 'src/OriginalSampleCache.cpp', 'src/OriginalProgramState.cpp', 'src/OriginalStateArchive.cpp', 'src/OriginalKeyedState.cpp', 'src/OriginalArchiveOpen.cpp', 'src/OriginalArchiveLookup.cpp', 'src/OriginalByteFile.cpp', 'src/OriginalFileArchive.cpp', 'src/OriginalFileOpen.cpp', 'src/OriginalCacheLifecycle.cpp', 'src/OriginalSampleFormat.cpp', 'src/OriginalWave.cpp', 'src/OriginalWaveChunks.cpp', 'src/OriginalWaveAdpcm.cpp', 'src/OriginalBufferedPcm.cpp', 'tests/ProgramSamplesProbe.cpp'),
               'program-state': ('src/OriginalStateArchive.cpp', 'src/OriginalKeyedState.cpp', 'src/OriginalProgramState.cpp', 'tests/ProgramStateProbe.cpp'),
               'keyed-state': ('src/OriginalStateArchive.cpp', 'src/OriginalKeyedState.cpp', 'tests/KeyedStateProbe.cpp'),
               'state-archive': ('src/OriginalStateArchive.cpp', 'tests/StateArchiveProbe.cpp'),
               'archive-open': ('src/OriginalArchiveOpen.cpp', 'src/OriginalArchiveLookup.cpp', 'src/OriginalByteFile.cpp', 'src/OriginalFileArchive.cpp', 'tests/ArchiveOpenProbe.cpp')}[source_kind]
    if kind in ('queued-classic-render', 'cached-classic-render', 'disk-classic-render', 'restarted-classic-render', 'notified-classic-render', 'file-client-classic-render', 'mapped-classic-render', 'worker-classic-render'):
        flags.append('-DELASTIK_CLASSIC_QUEUE_INTEGRATION=1')
        sources += ('src/OriginalRenderJobController.cpp', 'src/OriginalMappingSampleBinding.cpp')
    if kind in ('cached-classic-render', 'disk-classic-render', 'restarted-classic-render', 'notified-classic-render', 'file-client-classic-render', 'mapped-classic-render', 'worker-classic-render'):
        flags.append('-DELASTIK_RENDER_CACHE_INTEGRATION=1')
        sources += ('src/OriginalRenderCache.cpp',)
    if kind in ('disk-classic-render', 'restarted-classic-render', 'notified-classic-render', 'file-client-classic-render', 'mapped-classic-render', 'worker-classic-render'):
        flags.append('-DELASTIK_DISK_CACHE_INTEGRATION=1')
        sources += ('src/OriginalWaveWriter.cpp', 'src/OriginalWaveFile.cpp', 'src/OriginalWave.cpp', 'src/OriginalBufferedPcm.cpp')
    if kind in ('restarted-classic-render', 'notified-classic-render', 'file-client-classic-render', 'mapped-classic-render', 'worker-classic-render'):
        flags.append('-DELASTIK_RESTART_CACHE_INTEGRATION=1')
        sources += ('src/OriginalRenderCacheDirectory.cpp',)
    if kind in ('notified-classic-render', 'file-client-classic-render', 'mapped-classic-render', 'worker-classic-render'):
        flags.append('-DELASTIK_NOTIFICATION_INTEGRATION=1')
        sources += ('src/OriginalNotifications.cpp',)
    if kind in ('notifications', 'notification-threads', 'notified-classic-render', 'file-client-classic-render', 'mapped-classic-render', 'worker-classic-render'):
        flags.append('-pthread')
    if kind in ('file-client-classic-render','mapped-classic-render', 'worker-classic-render'):
        flags.append('-DELASTIK_FILE_CLIENT_INTEGRATION=1')
        sources += ('src/CachedSampleFile.cpp', 'src/OriginalFileClients.cpp', 'src/OriginalCacheLifecycle.cpp', 'src/OriginalCacheRefill.cpp')
    if kind in ('mapped-classic-render','worker-classic-render'):
        flags.append('-DELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION=1')
        sources += ('src/MappingFileRuntime.cpp','src/OriginalMappingFileClients.cpp')
    if kind == 'worker-classic-render':
        flags.append('-DELASTIK_WORKER_RUNTIME_INTEGRATION=1')
        sources += ('src/OriginalThreadRegistry.cpp','src/OriginalRenderWorkerLoop.cpp','src/NotificationThreads.cpp','src/RenderWorkers.cpp')
    if kind in ('cached-file','mapping-voice','mapping-file-runtime','render-worker-runtime','render-jobs'):
        flags.append('-pthread')
    command = [compiler] + flags + [str(root / name) for name in sources] + ['-o', str(output)]
    subprocess.run(command, check=True)
    print(json.dumps({'output': str(output), 'probe': kind, 'compiler': version.splitlines()[0],
                      'flags': flags, 'audio_unit_built': False}, indent=2))


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--compiler')
    p.add_argument('--kind', choices=['worker-classic-render', 'render-worker-runtime', 'thread-worker-policy', 'mapped-classic-render', 'mapping-file-runtime', 'mapping-voice', 'mapping-file-clients', 'file-clients', 'cached-file', 'file-client-classic-render', 'notification-threads', 'notified-classic-render', 'notifications', 'wave-cache-restart', 'restarted-classic-render', 'cache-directory', 'wave-file', 'disk-classic-render', 'wave-writer', 'cached-classic-render', 'render-cache', 'queued-classic-render', 'render-jobs', 'mapping-sample', 'render-cache-key', 'elastic-stream', 'elastic-spectral', 'elastic-frames', 'elastic-fft', 'elastic-resampler', 'planar-sum', 'voice-chunk', 'sample-format', 'buffered-pcm', 'sample-cache', 'sample-file', 'cache-refill', 'cache-lifecycle', 'timer', 'wave', 'wave-chunks', 'wave-adpcm', 'file-open', 'file-pipeline', 'file-archive', 'archive-wave', 'byte-file', 'archive-names', 'named-archive-wave', 'soundbank', 'property-list', 'soundbank-archive', 'state-archive', 'keyed-state', 'program-state', 'program-samples', 'program-voice', 'program-voice-render', 'program-voice-lifecycle', 'sample-render', 'classic-render', 'program-voice-filter', 'archive-open'], default='planar-sum')
    a = p.parse_args()
    build(a.output, a.compiler, a.kind)
