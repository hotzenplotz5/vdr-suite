#pragma once
class cPlugin {
public:
  virtual bool Service(const char *, void *) = 0;
  virtual ~cPlugin() = default;
};
class cPluginManager {
public:
  static cPlugin *CallFirstService(const char *, void *);
};
