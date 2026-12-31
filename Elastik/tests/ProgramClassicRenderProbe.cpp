#include "../src/OriginalClassicSampleProcessor.h"
#include "../src/OriginalProgramVoice.h"
#ifdef ELASTIK_FILE_CLIENT_INTEGRATION
#include "../src/CachedSampleFile.h"
#endif
#ifdef ELASTIK_CLASSIC_QUEUE_INTEGRATION
#include "QueuedClassicRender.h"
#endif

#include <array>
#include <cstdio>
#include <cstring>
#include <limits>

namespace {
using namespace elastik_state;

struct Fixture {
    int channels;
    int profile;
    int flush_blocks;
    int tail;
    int frames;
    int calls = 0;
    int flushed = 0;
    bool fail_read = false;
    std::vector<uint32_t> trace;

    void event(uint32_t op, uint32_t a = 0, uint32_t b = 0, uint32_t c = 0) {
        trace.insert(trace.end(), {op, a, b, c});
    }
};

int frame_count(void* p) { return static_cast<Fixture*>(p)->frames; }
void lock(void*) {}

bool read_source(void* p, float* const* outputs, int first, int count) {
    auto& f = *static_cast<Fixture*>(p);
    f.event(5, first, count);
    if (f.fail_read && (f.profile == 14 || first > 0)) return false;
    for (int channel = 0; channel < f.channels; ++channel) {
        for (int i = 0; i < count; ++i) {
            const int value = ((first + i) * 73 + channel * 1009) % 32768 - 16384;
            outputs[channel][i] = static_cast<float>(value) / 32768.0f;
        }
    }
    return true;
}

template <class T>
bool write(T value) { return std::fwrite(&value, sizeof(value), 1, stdout) == 1; }

bool playback(const ElastikOriginalSampleFile& file
#ifdef ELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION
    ,MappingFileRuntime& files,const MappingSampleBinding& binding,std::vector<unsigned char>& captured
#endif
) {
    ProgramMapping mapping{};
    mapping.mix.volume = 1.0f;
    mapping.loop.stop_degree = 360.0f;
    ProgramVoicePlayback voice{};
#ifdef ELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION
    (void)file;
    if(!files.trigger(voice,binding,mapping,2,36,95,0))return false;
    const auto emit=[&captured](const auto& value){const auto* p=reinterpret_cast<const unsigned char*>(&value);captured.insert(captured.end(),p,p+sizeof(value));return true;};
#else
    if (!trigger_program_voice(voice, mapping, file, 2, 36, 95, 0)) return false;
    const auto emit=[](const auto& value){return write(value);};
#endif
#if defined(ELASTIK_FILE_CLIENT_INTEGRATION) && !defined(ELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION)
    ElastikOriginalFileOpenState state{};state.file=const_cast<ElastikOriginalSampleFile*>(&file);
    auto cached=CachedSampleFile::create(OpenedSample(&state,[](ElastikOriginalFileOpenState*){}));
    if(!cached)return false;
    auto client=cached->acquire();auto ahead=cached->acquire();
    if(!client||!ahead||!client->prepare(0,elastik_original_file_frame_count(&file))||
       !ahead->set_range(0,elastik_original_file_frame_count(&file),0,1.0))return false;
    auto guard=client->lock();
    ElastikOriginalSampleHandle handle=client->handle();
#elif !defined(ELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION)
    ElastikOriginalSampleHandle handle{&file, nullptr, true};
#endif
    for (int frames : {31, 97, 129}) {
        std::array<std::vector<float>, 2> audio{std::vector<float>(frames + 8, 0.125f), std::vector<float>(frames + 8, 0.125f)};
        float* buffers[]{audio[0].data() + 4, audio[1].data() + 4};
#ifdef ELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION
        const auto result=files.render(voice,binding,mapping,buffers,2,frames);
#else
        const auto result = render_program_voice(voice, mapping, handle, buffers, 2, frames);
#endif
        if (!emit(result.status) || !emit(voice.loop.cursor)) return false;
        for (const auto& channel : audio) {
#ifdef ELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION
            const auto* p=reinterpret_cast<const unsigned char*>(channel.data());captured.insert(captured.end(),p,p+channel.size()*4);
#else
            if (!channel.empty() &&
            std::fwrite(channel.data(), sizeof(float), channel.size(), stdout) != channel.size()) return false;
#endif
        }
    }
    return true;
}
#ifdef ELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION
bool capture_playback(void* p,MappingFileRuntime& runtime,const MappingSampleBinding& binding){
    return binding.active_sample()&&playback(*binding.active_sample()->file,runtime,binding,*static_cast<std::vector<unsigned char>*>(p));
}
#endif

bool validation() {
    Fixture fixture{}; fixture.channels = 2;
    const ElastikOriginalSampleReader reader{&fixture, frame_count, read_source};
    ElastikOriginalSampleFile file{};
    file.channel_format = 2; file.sample_rate = 44100; file.reader = &reader; file.lock = file.unlock = lock;
    ProgramSampleRenderPlan plan{}; plan.kind = SampleTransformKind::Render; plan.stretch_ratio = plan.pitch_ratio = 1.0f;
    int passed = 0;
    for (int selector : {0, 1, 4, 5, 6}) {
        plan.processor_mode = selector;
        const auto result = render_classic_program_sample(file, plan);
        passed += result.status == SampleRenderStatus::InvalidProcessor && !result.sample;
    }
    plan.processor_mode = 2;
    for (float rate : {11024.0f, 384001.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
        file.sample_rate = rate;
        const auto result = render_classic_program_sample(file, plan);
        passed += result.status == SampleRenderStatus::InvalidProcessor && !result.sample;
    }
    file.sample_rate = 44100;
    for (float pitch : {0.125f, 8.0f}) {
        plan.pitch_ratio = pitch;
        const auto result = render_classic_program_sample(file, plan);
        passed += result.status == SampleRenderStatus::ProcessorFailed && !result.sample;
    }
    plan.pitch_ratio = 1.0f; file.reader = nullptr;
    const auto result = render_classic_program_sample(file, plan);
    passed += result.status == SampleRenderStatus::SourceUnavailable && !result.sample;
    return write(passed) && write(1);
}

bool run(const int* header) {
    if (!header[0]) return validation();
    std::string raw(header[0], '\0');
    if (std::fread(raw.data(), 1, raw.size(), stdin) != raw.size()) return false;
    const auto decoded = decode_program_state(raw);
    if (!decoded.program || decoded.program->mappings.size() != 1) return false;
    const auto& state = *decoded.program;
    const auto& mapping = state.mappings.front();
    const auto plan = plan_program_sample(mapping, state.tempo, state.algorithm, u"abc120source.WAV", 44100, header[1]);
    Fixture fixture{};
    fixture.channels = header[2]; fixture.profile = header[3]; fixture.flush_blocks = header[4];
    fixture.tail = header[5]; fixture.frames = header[1];
    fixture.fail_read = header[3] == 14 || header[3] == 15;
    const ElastikOriginalSampleReader reader{&fixture, frame_count, read_source};
    ElastikOriginalSampleFile file{};
    file.known_frames = header[1];
    file.channel_format = fixture.channels;
    file.sample_rate = 44100;
    file.reader = &reader;
    file.lock = file.unlock = lock;
#ifdef ELASTIK_CLASSIC_QUEUE_INTEGRATION
#ifdef ELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION
    std::vector<unsigned char> captured;
    const auto result=elastik_test::queued_classic_render(file,plan,&captured,capture_playback);
#else
    const auto result = elastik_test::queued_classic_render(file, plan);
#endif
#else
    const auto result = render_classic_program_sample(file, plan);
#endif
    const int actual = result.sample ? elastik_original_file_frame_count(result.sample->file) : 0;
    if (!write(result.status) || !write(result.expected_frames) || !write(actual) || !write(result.tail_gain) ||
        !write(static_cast<uint32_t>(fixture.trace.size()))) return false;
    if (std::fwrite(fixture.trace.data(), sizeof(uint32_t), fixture.trace.size(), stdout) != fixture.trace.size()) return false;
    if (!result.sample) return true;
    if (result.sample->file->channel_format != file.channel_format || result.sample->file->sample_rate != file.sample_rate) return false;
    std::array<std::vector<float>, 2> audio{std::vector<float>(actual), std::vector<float>(actual)};
    float* outputs[]{audio[0].data(), audio[1].data()};
    if (!result.sample->file->reader->read(result.sample->file->reader->context, outputs, 0, actual)) return false;
    for (const auto& channel : audio) {
        if (!channel.empty() &&
            std::fwrite(channel.data(), sizeof(float), channel.size(), stdout) != channel.size()) return false;
    }
#ifdef ELASTIK_MAPPING_FILE_RUNTIME_INTEGRATION
    return actual<=1||fixture.channels==1||(!captured.empty()&&std::fwrite(captured.data(),1,captured.size(),stdout)==captured.size());
#else
    return actual <= 1 || fixture.channels == 1 || playback(*result.sample->file);
#endif
}
} // namespace

int main() {
    for (;;) {
        int header[6];
        const auto count = std::fread(header, sizeof(int), 6, stdin);
        if (!count && std::feof(stdin)) return 0;
        if (count != 6 || !run(header) || std::fflush(stdout)) return 2;
    }
}
