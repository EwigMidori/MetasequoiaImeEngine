#include "libpinyin_ngram.h"

#include "quanpin_query.h"

#include <cmath>
#include <mutex>
#include <sqlite3.h>

namespace quanpin
{
namespace
{

constexpr const char *kStartToken = "<start>";

double interpolate_logp(double lambda, std::int64_t uni_next, std::int64_t uni_prev, std::int64_t bi,
                        double uni_total)
{
    const double total = uni_total > 1.0 ? uni_total : 1.0;
    const double p_uni = ((uni_next > 0 ? static_cast<double>(uni_next) : 0.5)) / total;
    double p_bi = 0.0;
    if (uni_prev > 0 && bi > 0)
        p_bi = static_cast<double>(bi) / static_cast<double>(uni_prev);
    const double p = lambda * p_bi + (1.0 - lambda) * p_uni;
    const double clamped = p > 1e-18 ? p : 1e-18;
    return std::log(clamped);
}

class SqliteLatticeNgram final : public LatticeNgram
{
  public:
    SqliteLatticeNgram(sqlite3 *db, std::unordered_map<std::string, std::int64_t> unigrams, double uni_total,
                       double lambda)
        : db_(db), unigrams_(std::move(unigrams)), uni_total_(uni_total), lambda_(lambda)
    {
        sqlite3_prepare_v2(db_, "SELECT c FROM bi WHERE prev=? AND next=?", -1, &stmt_, nullptr);
    }

    ~SqliteLatticeNgram() override
    {
        if (stmt_)
            sqlite3_finalize(stmt_);
        if (db_)
            sqlite3_close(db_);
    }

    double interpolated_logp(const std::string &prev, const std::string &next) const override
    {
        const std::string &left = prev.empty() ? kStartToken : prev;
        const auto uni_next = unigrams_.count(next) ? unigrams_.at(next) : 0;
        const auto uni_prev = unigrams_.count(left) ? unigrams_.at(left) : 0;
        std::int64_t bi = 0;
        if (stmt_)
        {
            std::lock_guard<std::mutex> lock(mu_);
            sqlite3_reset(stmt_);
            sqlite3_bind_text(stmt_, 1, left.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt_, 2, next.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(stmt_) == SQLITE_ROW)
                bi = sqlite3_column_int64(stmt_, 0);
        }
        return interpolate_logp(lambda_, uni_next, uni_prev, bi, uni_total_);
    }

  private:
    sqlite3 *db_ = nullptr;
    sqlite3_stmt *stmt_ = nullptr;
    std::unordered_map<std::string, std::int64_t> unigrams_;
    double uni_total_ = 1.0;
    double lambda_ = 0.6;
    mutable std::mutex mu_;
};

} // namespace

std::string bigram_pair_key(const std::string &prev, const std::string &next)
{
    std::string key;
    key.reserve(prev.size() + next.size() + 1);
    key.append(prev);
    key.push_back('\x1f');
    key.append(next);
    return key;
}

MemoryLatticeNgram::MemoryLatticeNgram(std::unordered_map<std::string, std::int64_t> unigrams,
                                       std::unordered_map<std::string, std::int64_t> bigrams, double lambda)
    : unigrams_(std::move(unigrams)), bigrams_(std::move(bigrams)), lambda_(lambda)
{
    uni_total_ = 0;
    for (const auto &kv : unigrams_)
        uni_total_ += static_cast<double>(kv.second);
    if (uni_total_ < 1.0)
        uni_total_ = 1.0;
}

double MemoryLatticeNgram::interpolated_logp(const std::string &prev, const std::string &next) const
{
    const std::string &left = prev.empty() ? kStartToken : prev;
    const auto uni_next = unigrams_.count(next) ? unigrams_.at(next) : 0;
    const auto uni_prev = unigrams_.count(left) ? unigrams_.at(left) : 0;
    const auto it = bigrams_.find(bigram_pair_key(left, next));
    const std::int64_t bi = it == bigrams_.end() ? 0 : it->second;
    return interpolate_logp(lambda_, uni_next, uni_prev, bi, uni_total_);
}

std::unique_ptr<LatticeNgram> load_libpinyin_ngram_sqlite(const std::string &path, double lambda)
{
    sqlite3 *db = nullptr;
    if (sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK)
    {
        if (db)
            sqlite3_close(db);
        return nullptr;
    }

    std::unordered_map<std::string, std::int64_t> unigrams;
    double total = 0;
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT phrase, c FROM uni", -1, &stmt, nullptr) == SQLITE_OK)
    {
        while (sqlite3_step(stmt) == SQLITE_ROW)
        {
            const char *phrase = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
            const auto c = sqlite3_column_int64(stmt, 1);
            if (phrase && c > 0)
            {
                unigrams.emplace(phrase, c);
                total += static_cast<double>(c);
            }
        }
    }
    if (stmt)
        sqlite3_finalize(stmt);

    if (unigrams.empty())
    {
        sqlite3_close(db);
        return nullptr;
    }
    return std::unique_ptr<LatticeNgram>(new SqliteLatticeNgram(db, std::move(unigrams), total, lambda));
}

const LatticeNgram *default_libpinyin_ngram()
{
    static std::unique_ptr<LatticeNgram> instance = []() -> std::unique_ptr<LatticeNgram> {
        const std::string db = get_default_db_path();
        const auto slash = db.find_last_of("\\/");
        const std::string dir = slash == std::string::npos ? std::string() : db.substr(0, slash + 1);
        return load_libpinyin_ngram_sqlite(dir + "libpinyin_ngram.sqlite");
    }();
    return instance.get();
}

} // namespace quanpin
