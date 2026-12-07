#include "vanetza_integration/context/tx_bridge/tx_completion.h"

#include <iostream>
#include <string>

int main()
{
    int callbackCalls = 0;
    ns3::TxCompletionResult observed{};

    ns3::TxCompletion completion(
        [&callbackCalls, &observed](const ns3::TxCompletionResult& result)
        {
            ++callbackCalls;
            observed = result;
        });

    const bool firstAccepted = completion.Complete({
        ns3::TxCompletionStatus::Failure,
        1234,
        "basic_header_validation_failed"
    });

    const bool secondAccepted = completion.Complete({
        ns3::TxCompletionStatus::Success,
        5678,
        "TX_COMPLETE"
    });

    const bool firstResultRetained =
        observed.status == ns3::TxCompletionStatus::Failure &&
        observed.completedAtSimUs == 1234 &&
        observed.reason == "basic_header_validation_failed";

    const bool ok =
        firstAccepted &&
        !secondAccepted &&
        callbackCalls == 1 &&
        completion.IsCompleted() &&
        firstResultRetained;

    std::cout << (firstAccepted ? "PASS " : "FAIL ")
              << "FIRST_TERMINAL_RESULT_ACCEPTED\n";
    std::cout << (!secondAccepted ? "PASS " : "FAIL ")
              << "SECOND_TERMINAL_RESULT_REJECTED\n";
    std::cout << (callbackCalls == 1 ? "PASS " : "FAIL ")
              << "CALLBACK_INVOKED_EXACTLY_ONCE\n";
    std::cout << (firstResultRetained ? "PASS " : "FAIL ")
              << "FIRST_TERMINAL_RESULT_RETAINED\n";
    std::cout << (completion.IsCompleted() ? "PASS " : "FAIL ")
              << "COMPLETION_STATE_TERMINAL\n";

    if (!ok)
    {
        return 1;
    }

    std::cout << "TX_COMPLETION_SINGLE_TERMINAL=PASS\n";
    return 0;
}
