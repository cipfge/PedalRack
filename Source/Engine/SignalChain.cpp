#include "SignalChain.h"

size_t SignalChain::find(Id id) const
{
    const auto& order = orders[latest];
    for (size_t i = 0; i < order.count; ++i)
        if (storage[order.slots[i]]->getInstanceId() == id)
            return i;
    return capacity;
}

bool SignalChain::reclaim()
{
    if (acknowledged.load(std::memory_order_acquire) != latest)
        return false;

    std::array<bool, 2 * capacity> used {};
    const auto& order = orders[latest];
    for (size_t i = 0; i < order.count; ++i)
        used[order.slots[i]] = true;
    for (size_t i = 0; i < storage.size(); ++i)
        if (!used[i])
            storage[i].reset();
    return true;
}

bool SignalChain::collectRetired()
{
    std::scoped_lock lock(control);
    return reclaim();
}

void SignalChain::publish(const Order& order)
{
    latest = !latest;
    orders[latest] = order;
    published.store(latest, std::memory_order_release);
    if (!running)
    {
        beginBuffer();
        reclaim();
    }
}

SignalChain::Result SignalChain::append(std::unique_ptr<ProcessingBlock>& block, Id& added, size_t position)
{
    auto order = orders[latest];
    if (!block)
        return Result::invalid;
    if (position == capacity && order.count == capacity)
        return Result::full;

    if (running)
        block->prepare(spec);
    added = block->getInstanceId();
    size_t slot = 0;
    while (storage[slot])
        ++slot;
    storage[slot] = std::move(block);
    order.slots[position == capacity ? order.count++ : position] = slot;
    publish(order);
    return Result::ok;
}

SignalChain::Result SignalChain::add(std::unique_ptr<ProcessingBlock>&& block, Id& added)
{
    std::scoped_lock lock(control);
    return reclaim() ? append(block, added) : Result::busy;
}

SignalChain::Result SignalChain::replace(Id id, std::unique_ptr<ProcessingBlock> block, Id& added)
{
    std::scoped_lock lock(control);
    if (!reclaim())
        return Result::busy;
    const auto position = find(id);
    return position == capacity ? Result::invalid : append(block, added, position);
}

SignalChain::Result SignalChain::duplicate(Id source, Id& added)
{
    std::scoped_lock lock(control);
    if (!reclaim())
        return Result::busy;
    const auto index = find(source);
    if (index == capacity)
        return Result::invalid;
    if (orders[latest].count == capacity)
        return Result::full;
    const auto& original = storage[orders[latest].slots[index]];
    auto copy = original->duplicate();
    if (copy)
        copy->setBypassed(original->isBypassed());
    return append(copy, added);
}

SignalChain::Result SignalChain::remove(Id id)
{
    std::scoped_lock lock(control);
    if (!reclaim())
        return Result::busy;
    auto order = orders[latest];
    const auto index = find(id);
    if (index == capacity)
        return Result::invalid;
    for (auto i = index + 1; i < order.count; ++i)
        order.slots[i - 1] = order.slots[i];
    --order.count;
    publish(order);
    return Result::ok;
}

SignalChain::Result SignalChain::move(Id id, size_t position)
{
    std::scoped_lock lock(control);
    if (!reclaim())
        return Result::busy;
    auto order = orders[latest];
    auto index = find(id);
    if (index == capacity || position >= order.count)
        return Result::invalid;
    while (index != position)
    {
        const auto next = index < position ? index + 1 : index - 1;
        std::swap(order.slots[index], order.slots[next]);
        index = next;
    }
    publish(order);
    return Result::ok;
}

bool SignalChain::setBypassed(Id id, bool bypassed)
{
    std::scoped_lock lock(control);
    const auto index = find(id);
    if (index == capacity)
        return false;
    storage[orders[latest].slots[index]]->setBypassed(bypassed);
    return true;
}

std::vector<SignalChain::Id> SignalChain::orderIds()
{
    std::scoped_lock lock(control);
    std::vector<Id> ids;
    const auto& order = orders[latest];
    for (size_t i = 0; i < order.count; ++i)
        ids.push_back(storage[order.slots[i]]->getInstanceId());
    return ids;
}

int SignalChain::latencySamples()
{
    std::scoped_lock lock(control);
    int total = 0;
    const auto& order = orders[latest];
    for (size_t i = 0; i < order.count; ++i)
        total += storage[order.slots[i]]->latencySamples();
    return total;
}

void SignalChain::prepare(const ProcessingBlock::Spec& newSpec)
{
    std::scoped_lock lock(control);
    beginBuffer();
    reclaim();
    spec = newSpec;
    for (auto& block : storage)
        if (block)
            block->prepare(spec);
    running = true;
}

void SignalChain::stop()
{
    std::scoped_lock lock(control);
    running = false;
    beginBuffer();
    reclaim();
}

void SignalChain::beginBuffer() noexcept
{
    active = published.load(std::memory_order_acquire);
    // No further reads from the old order or its removed slots.
    acknowledged.store(active, std::memory_order_release);
    const auto& order = orders[active];
    double duration = 0;
    for (size_t i = 0; i < order.count; ++i)
        duration += storage[order.slots[i]]->tailSeconds();
    tail.store(duration);
}

void SignalChain::process(ProcessingBlock::Audio audio) noexcept
{
    const auto& order = orders[active];
    for (size_t i = 0; i < order.count; ++i)
    {
        auto& block = *storage[order.slots[i]];
        if (!block.isBypassed() || block.handlesBypass())
            block.process(audio);
    }
}

void SignalChain::reset() noexcept
{
    const auto& order = orders[active];
    for (size_t i = 0; i < order.count; ++i)
        storage[order.slots[i]]->reset();
}

bool SignalChain::publishRack(const std::vector<std::reference_wrapper<Entry>>& entries)
{
    std::scoped_lock lock(control);
    if (entries.size() > capacity || !reclaim())
        return false;

    // Validate the whole order before taking ownership of any incoming block.
    Order next;
    for (Entry& entry : entries)
    {
        if (!entry.incoming)
        {
            const auto index = find(entry.id);
            if (index >= capacity)
                return false;
            next.slots[next.count] = orders[latest].slots[index];
        }
        ++next.count;
    }
    size_t available = 0;
    for (size_t i = 0; i < entries.size(); ++i)
    {
        auto& entry = entries[i].get();
        if (entry.incoming)
        {
            while (storage[available])
                ++available;
            entry.id = entry.incoming->getInstanceId();
            storage[available] = std::move(entry.incoming);
            next.slots[i] = available++;
        }
    }
    publish(next);
    return true;
}
