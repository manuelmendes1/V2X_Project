"""SREM metrics helpers."""


def srem_summary(events):
    result = {
        "packets": 0,
        "messages": 0,
        "requests": 0,
        "delivered": 0,
        "rejected": 0,
    }
    for event in events:
        if event.get("payload_type") != "SREM":
            continue
        result["packets"] += 1
        result["messages"] += event.get("message_count", 1)
        result["requests"] += event.get("request_count", 0)
        if event.get("delivered"):
            result["delivered"] += 1
        if event.get("reason"):
            result["rejected"] += 1
    return result
