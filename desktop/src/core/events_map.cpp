
#include "src/core/events_map.h"

#ifndef HAOMA_EVENTS_MAP_NO_ASSERTS

namespace haoma::desktop {
namespace {

static_assert(wire::kProtocolVersion == kReadAgainstProtocolVersion,
              "frame.go has a new protocol version: read the changed frames "
              "again, then update kReadAgainstProtocolVersion");

constexpr auto kIndex = MakeIndex(kEventsMap);

constexpr auto kIgnoreName = [](std::string_view  ) {};

static_assert(EveryFrameHasARow(kIndex, kIgnoreName),
              "a frame has no row in kEventsMap; the test lists which");
static_assert(FrameRowsNameRealFrames(kIndex, kIgnoreName),
              "a haoma row names no frame; the test lists which");
static_assert(FramesHaveTheRightKind(kIndex, kIgnoreName),
              "a frame's rows do not fit its direction; the test lists which");
static_assert(UnusedFramesStandAlone(kIndex, kIgnoreName),
              "an unused frame has another row; the test lists which");
static_assert(SourcesFitKinds(kIndex, kIgnoreName),
              "a row's kind does not fit its source; the test lists which");
static_assert(NoDuplicateRows(kIndex, kIgnoreName),
              "two rows share source, kind and name; the test lists which");
static_assert(LinksNameRows(kIndex, kIgnoreName),
              "a link or then names no row of the right kind; the test lists which");
static_assert(LinksFit(kIndex, kIgnoreName),
              "a row has more links or then than the cap; the test lists which");
static_assert(RepliesAreLinked(kIndex, kIgnoreName),
              "a reply is the link of no request; the test lists which");
static_assert(NamedEventsHaveRows(kIndex, kIgnoreName),
              "a keeper verb or event, system event, person action or disk request has no "
              "row; the test lists which");
static_assert(RowsNameKnownEvents(kIndex, kIgnoreName),
              "a keeper, system, person or disk row names no constant; the test lists which");

}  
}  

#endif  
