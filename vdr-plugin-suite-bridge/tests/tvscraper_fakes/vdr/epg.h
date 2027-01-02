#pragma once
class cEvent {
public:
  unsigned int EventID() const { return 42; }
  const char *Title() const { return "fixture"; }
};
