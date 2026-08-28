#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>

namespace quanpin
{

// Interpolated log P(next | prev) = log(λ P_bi + (1-λ) P_uni).
// Counts come from libpinyin interpolation2.text (the source of bigram.db).
class LatticeNgram
{
  public:
    virtual ~LatticeNgram() = default;
    virtual double interpolated_logp(const std::string &prev, const std::string &next) const = 0;
};

class MemoryLatticeNgram final : public LatticeNgram
{
  public:
    MemoryLatticeNgram(std::unordered_map<std::string, std::int64_t> unigrams,
                       std::unordered_map<std::string, std::int64_t> bigrams, double lambda = 0.6);

    double interpolated_logp(const std::string &prev, const std::string &next) const override;

  private:
    std::unordered_map<std::string, std::int64_t> unigrams_;
    std::unordered_map<std::string, std::int64_t> bigrams_;
    double lambda_ = 0.6;
    double uni_total_ = 1.0;
};

// SQLite schema (see tools/import_libpinyin_interpolation.py):
//   uni(phrase TEXT PRIMARY KEY, c INTEGER)
//   bi(prev TEXT, next TEXT, c INTEGER, PRIMARY KEY(prev, next))
std::unique_ptr<LatticeNgram> load_libpinyin_ngram_sqlite(const std::string &path, double lambda = 0.6);

// Sibling of msime.db: <dir>/libpinyin_ngram.sqlite. Null if the file is missing.
const LatticeNgram *default_libpinyin_ngram();

std::string bigram_pair_key(const std::string &prev, const std::string &next);

} // namespace quanpin
