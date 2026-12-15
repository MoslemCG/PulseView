#include "InternetTraffic.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <evntrace.h>
#include <evntcons.h>
#include <atomic>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace pulse {
namespace {
constexpr GUID provider{0x7dd42a49,0x5329,0x4832,{0x8d,0xfd,0x43,0xd9,0x79,0x15,0x3a,0x88}};
constexpr wchar_t name[] = L"PulseView.InternetTraffic";
struct Properties {
    EVENT_TRACE_PROPERTIES trace{};
    wchar_t logger[128]{};
    Properties() {
        trace.Wnode.BufferSize = sizeof(Properties);
        trace.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
        trace.Wnode.ClientContext = 1; // QPC
        trace.LoggerNameOffset = offsetof(Properties, logger);
        trace.LogFileMode = EVENT_TRACE_REAL_TIME_MODE | EVENT_TRACE_NO_PER_PROCESSOR_BUFFERING;
        trace.FlushTimer = 1;
    }
};

ULONG ReadPrefixes(std::vector<LocalPrefix>& local) {
    PMIB_IF_TABLE2 links = nullptr;
    if (const auto status = GetIfTable2(&links)) return status;
    std::unique_ptr<MIB_IF_TABLE2, decltype(&FreeMibTable)> linkGuard(links, FreeMibTable);
    PMIB_UNICASTIPADDRESS_TABLE table = nullptr;
    const auto status = GetUnicastIpAddressTable(AF_UNSPEC, &table);
    if (status != ERROR_SUCCESS) return status;
    std::unique_ptr<MIB_UNICASTIPADDRESS_TABLE, decltype(&FreeMibTable)> guard(table, FreeMibTable);
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const auto& row = table->Table[i];
        LocalPrefix p;
        if (row.Address.si_family == AF_INET) {
            p.length = 4;
            std::memcpy(p.address.data(), &row.Address.Ipv4.sin_addr, 4);
        } else if (row.Address.si_family == AF_INET6) {
            p.length = 16;
            std::memcpy(p.address.data(), &row.Address.Ipv6.sin6_addr, 16);
        } else continue;
        p.bits = row.OnLinkPrefixLength;
        if (!p.bits || p.bits > p.length * 8) p.bits = p.length * 8;
        for (ULONG j = 0; j < links->NumEntries; ++j) {
            const auto& link = links->Table[j];
            if (link.InterfaceLuid.Value != row.InterfaceLuid.Value) continue;
            p.physical = link.OperStatus == IfOperStatusUp &&
                         link.InterfaceAndOperStatusFlags.HardwareInterface &&
                         link.Type != IF_TYPE_SOFTWARE_LOOPBACK && link.Type != IF_TYPE_TUNNEL;
            break;
        }
        local.push_back(p);
    }
    std::sort(local.begin(), local.end());
    return ERROR_SUCCESS;
}
}

struct InternetTraffic::Session {
    TRACEHANDLE trace{}, consumer = INVALID_PROCESSTRACE_HANDLE;
    std::thread worker;
    std::atomic<ULONG> error{};
    std::mutex mutex;
    std::vector<LocalPrefix> local;
    // ETW flushes in batches. Group only byte counts by event time, so rates
    // remain meaningful even when the user requests sub-second sampling.
    std::map<LONGLONG, TrafficBytes> buckets;
    LONGLONG frequency{}, start{}, previous{}, epoch{};
    bool incomplete = false;

    LONGLONG Bucket(LONGLONG ticks) const { return (ticks - start) * 20 / frequency; }
    static void WINAPI OnEvent(PEVENT_RECORD event) noexcept {
        const auto& h = event->EventHeader;
        if (h.ProviderId != provider) return;
        auto& self = *static_cast<Session*>(event->UserContext);
        try {
            std::lock_guard lock(self.mutex);
            const auto time = self.Bucket(h.TimeStamp.QuadPart);
            if (time < self.epoch) return;
            if (time < self.previous) { self.incomplete = true; return; }
            if (!CountInternetEvent(h.EventDescriptor.Id, h.EventDescriptor.Version,
                    {static_cast<const std::uint8_t*>(event->UserData), event->UserDataLength},
                    self.local, self.buckets[time])) self.error = ERROR_INVALID_DATA;
        } catch (...) { self.error = ERROR_NOT_ENOUGH_MEMORY; }
    }
    ULONG Start() {
        if (auto status = ReadPrefixes(local)) return status;
        LARGE_INTEGER qpc{};
        QueryPerformanceFrequency(&qpc); frequency = qpc.QuadPart;
        QueryPerformanceCounter(&qpc); start = qpc.QuadPart;
        Properties props;
        TRACEHANDLE id{};
        if (auto status = StartTraceW(&id, name, &props.trace)) return status;
        trace = id;
        EVENT_TRACE_LOGFILEW log{};
        log.LoggerName = props.logger;
        log.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD | PROCESS_TRACE_MODE_RAW_TIMESTAMP;
        log.Context = this;
        log.EventRecordCallback = OnEvent;
        consumer = OpenTraceW(&log);
        if (consumer == INVALID_PROCESSTRACE_HANDLE) return GetLastError();
        if (auto status = EnableTraceEx2(trace, &provider, EVENT_CONTROL_CODE_ENABLE_PROVIDER,
                                        TRACE_LEVEL_INFORMATION, 0x30, 0, 0, nullptr)) return status;
        try {
            worker = std::thread([this] {
                const auto status = ProcessTrace(&consumer, 1, nullptr, nullptr);
                error = status ? status : ERROR_OPERATION_ABORTED;
            });
        } catch (...) { return ERROR_NOT_ENOUGH_MEMORY; }
        return ERROR_SUCCESS;
    }
    void Close() {
        if (trace) {
            Properties props;
            ControlTraceW(trace, nullptr, &props.trace, EVENT_TRACE_CONTROL_STOP);
            trace = 0;
        }
        if (consumer != INVALID_PROCESSTRACE_HANDLE) CloseTrace(consumer);
        if (worker.joinable()) worker.join();
        consumer = INVALID_PROCESSTRACE_HANDLE;
    }
    ~Session() { Close(); }

    Sample Read(InternetUsage& usage) {
        Properties props;
        if (auto status = ControlTraceW(trace, nullptr, &props.trace, EVENT_TRACE_CONTROL_QUERY)) {
            error = status;
            return {};
        }
        if (props.trace.EventsLost || props.trace.RealTimeBuffersLost) {
            error = ERROR_BUFFER_OVERFLOW;
            return {};
        }
        std::vector<LocalPrefix> updated;
        if (auto status = ReadPrefixes(updated)) { error = status; return {}; }
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        // Allow one full flush interval plus 250 ms of delivery jitter.
        const auto end = Bucket(now.QuadPart) - 25;
        std::lock_guard lock(mutex);
        if (local != updated) {
            // Discard the interval spanning a VPN or adapter change, including
            // delayed events still queued by Windows under the old addresses.
            local.swap(updated);
            buckets.clear();
            previous = epoch = Bucket(now.QuadPart) + 1;
            incomplete = false;
        }
        if (std::none_of(local.begin(), local.end(), [](const auto& p){ return p.physical; })) {
            buckets.clear();
            return {{}, {}, "No active physical adapter address for Internet tracing"};
        }
        if (end <= previous) return {};
        TrafficBytes sum;
        while (!buckets.empty() && buckets.begin()->first < end) {
            sum.Add(buckets.begin()->second);
            buckets.erase(buckets.begin());
        }
        const double seconds = static_cast<double>(end - previous) / 20;
        previous = end;
        if (incomplete) { incomplete = false; return {}; }
        if (!usage.Record(sum)) return {};
        return {static_cast<double>(sum.received) / seconds, static_cast<double>(sum.sent) / seconds, {}, seconds};
    }
};

InternetTraffic::InternetTraffic() = default;
InternetTraffic::~InternetTraffic() = default;
void InternetTraffic::Stop() { session_.reset(); }
InternetTraffic::Sample InternetTraffic::Read() {
    if (!session_) {
        session_ = std::make_unique<Session>();
        if (const auto status = session_->Start()) session_->error = status;
    }
    auto sample = session_->error ? Sample{} : session_->Read(usage_);
    if (const ULONG status = session_->error) {
        session_->Close();
        session_->error = status;
        sample = {};
        sample.error = status == ERROR_ACCESS_DENIED ? "Windows denied tracing access. Run as administrator or use a Performance Log Users account." :
                       "Internet tracing unavailable · Windows error " + std::to_string(status);
    }
    return sample;
}
}
