#pragma once

// Copy-on-write wrapper around std::vector<T>. Copying a CowVec shares the underlying vector via
// std::shared_ptr; mutating operations detach only when shared (use_count() > 1). Implicitly
// converts to const std::vector<T>& so read-only callers work without signature changes.

#include <cstddef>
#include <initializer_list>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

namespace gta6d {

template <typename T>
class CowVec {
 public:
  using value_type = T;
  using size_type = typename std::vector<T>::size_type;
  using difference_type = typename std::vector<T>::difference_type;
  using reference = typename std::vector<T>::reference;
  using const_reference = typename std::vector<T>::const_reference;
  using pointer = typename std::vector<T>::pointer;
  using const_pointer = typename std::vector<T>::const_pointer;
  using iterator = typename std::vector<T>::iterator;
  using const_iterator = typename std::vector<T>::const_iterator;
  using reverse_iterator = typename std::vector<T>::reverse_iterator;
  using const_reverse_iterator = typename std::vector<T>::const_reverse_iterator;

  CowVec() = default;
  CowVec(const CowVec&) = default;
  CowVec(CowVec&&) noexcept = default;
  CowVec& operator=(const CowVec&) = default;
  CowVec& operator=(CowVec&&) noexcept = default;

  CowVec(std::initializer_list<T> init) {
    if (init.size() > 0) data_ = std::make_shared<std::vector<T>>(init);
  }
  explicit CowVec(size_type count) {
    if (count > 0) data_ = std::make_shared<std::vector<T>>(count);
  }
  CowVec(size_type count, const T& value) {
    if (count > 0) data_ = std::make_shared<std::vector<T>>(count, value);
  }
  template <typename InputIt, std::enable_if_t<!std::is_integral_v<InputIt>, int> = 0>
  CowVec(InputIt first, InputIt last) {
    auto v = std::make_shared<std::vector<T>>(first, last);
    if (!v->empty()) data_ = std::move(v);
  }
  CowVec(const std::vector<T>& v) {
    if (!v.empty()) data_ = std::make_shared<std::vector<T>>(v);
  }
  CowVec(std::vector<T>&& v) {
    if (!v.empty()) data_ = std::make_shared<std::vector<T>>(std::move(v));
  }

  CowVec& operator=(std::initializer_list<T> init) {
    if (init.size() == 0) {
      data_.reset();
    } else if (data_ && data_.use_count() == 1) {
      data_->assign(init);
    } else {
      data_ = std::make_shared<std::vector<T>>(init);
    }
    return *this;
  }
  CowVec& operator=(const std::vector<T>& v) {
    if (v.empty()) {
      data_.reset();
    } else if (data_ && data_.use_count() == 1) {
      *data_ = v;
    } else {
      data_ = std::make_shared<std::vector<T>>(v);
    }
    return *this;
  }
  CowVec& operator=(std::vector<T>&& v) {
    if (v.empty()) {
      data_.reset();
    } else {
      data_ = std::make_shared<std::vector<T>>(std::move(v));
    }
    return *this;
  }

  // Read-only access: never allocates and never detaches.
  const std::vector<T>& vec() const noexcept { return data_ ? *data_ : EmptyVec(); }
  operator const std::vector<T>&() const noexcept { return vec(); }

  bool empty() const noexcept { return !data_ || data_->empty(); }
  size_type size() const noexcept { return data_ ? data_->size() : 0; }
  size_type capacity() const noexcept { return data_ ? data_->capacity() : 0; }
  const_pointer data() const noexcept { return data_ ? data_->data() : nullptr; }

  const_reference operator[](size_type i) const noexcept { return (*data_)[i]; }
  const_reference at(size_type i) const { return vec().at(i); }
  const_reference front() const noexcept { return data_->front(); }
  const_reference back() const noexcept { return data_->back(); }

  const_iterator begin() const noexcept { return vec().begin(); }
  const_iterator end() const noexcept { return vec().end(); }
  const_iterator cbegin() const noexcept { return vec().cbegin(); }
  const_iterator cend() const noexcept { return vec().cend(); }
  const_reverse_iterator rbegin() const noexcept { return vec().rbegin(); }
  const_reverse_iterator rend() const noexcept { return vec().rend(); }
  const_reverse_iterator crbegin() const noexcept { return vec().crbegin(); }
  const_reverse_iterator crend() const noexcept { return vec().crend(); }

  // Sharing and identity inspection.
  long use_count() const noexcept { return data_.use_count(); }
  bool shared() const noexcept { return data_ && data_.use_count() > 1; }
  bool same_storage(const CowVec& other) const noexcept {
    return data_ == other.data_ || (empty() && other.empty());
  }

  // Mutating access: detaches only if shared.
  std::vector<T>& mutable_vec() { return Detach(); }
  pointer data() { return data_ ? Detach().data() : nullptr; }

  reference operator[](size_type i) { return Detach()[i]; }
  reference at(size_type i) { return Detach().at(i); }
  reference front() { return Detach().front(); }
  reference back() { return Detach().back(); }

  iterator begin() { return Detach().begin(); }
  iterator end() { return Detach().end(); }
  reverse_iterator rbegin() { return Detach().rbegin(); }
  reverse_iterator rend() { return Detach().rend(); }

  void reserve(size_type n) {
    if (n == 0) return;
    if (!data_) {
      data_ = std::make_shared<std::vector<T>>();
      data_->reserve(n);
    } else if (data_.use_count() == 1) {
      data_->reserve(n);
    } else {
      auto copy = std::make_shared<std::vector<T>>();
      copy->reserve(n > data_->size() ? n : data_->size());
      copy->insert(copy->end(), data_->begin(), data_->end());
      data_ = std::move(copy);
    }
  }

  void resize(size_type count) {
    if (count == 0) {
      clear();
      return;
    }
    Detach().resize(count);
  }
  void resize(size_type count, const T& value) {
    if (count == 0) {
      clear();
      return;
    }
    Detach().resize(count, value);
  }

  void clear() noexcept {
    if (!data_) return;
    if (data_.use_count() == 1) {
      data_->clear();
    } else {
      data_.reset();
    }
  }

  void push_back(const T& value) { Detach().push_back(value); }
  void push_back(T&& value) { Detach().push_back(std::move(value)); }

  template <typename... Args>
  reference emplace_back(Args&&... args) {
    return Detach().emplace_back(std::forward<Args>(args)...);
  }

  void pop_back() { Detach().pop_back(); }

  void assign(size_type count, const T& value) {
    if (count == 0) {
      clear();
      return;
    }
    if (data_ && data_.use_count() == 1) {
      data_->assign(count, value);
    } else {
      data_ = std::make_shared<std::vector<T>>(count, value);
    }
  }
  template <typename InputIt, std::enable_if_t<!std::is_integral_v<InputIt>, int> = 0>
  void assign(InputIt first, InputIt last) {
    if (data_ && data_.use_count() == 1) {
      data_->assign(first, last);
    } else {
      auto v = std::make_shared<std::vector<T>>(first, last);
      data_ = v->empty() ? nullptr : std::move(v);
    }
  }
  void assign(std::initializer_list<T> init) { *this = init; }

  iterator insert(const_iterator pos, const T& value) {
    const difference_type offset = pos - vec().cbegin();
    auto& v = Detach();
    return v.insert(v.cbegin() + offset, value);
  }
  iterator insert(const_iterator pos, T&& value) {
    const difference_type offset = pos - vec().cbegin();
    auto& v = Detach();
    return v.insert(v.cbegin() + offset, std::move(value));
  }
  iterator insert(const_iterator pos, size_type count, const T& value) {
    const difference_type offset = pos - vec().cbegin();
    auto& v = Detach();
    return v.insert(v.cbegin() + offset, count, value);
  }
  template <typename InputIt, std::enable_if_t<!std::is_integral_v<InputIt>, int> = 0>
  iterator insert(const_iterator pos, InputIt first, InputIt last) {
    const difference_type offset = pos - vec().cbegin();
    auto& v = Detach();
    return v.insert(v.cbegin() + offset, first, last);
  }
  iterator insert(const_iterator pos, std::initializer_list<T> init) {
    const difference_type offset = pos - vec().cbegin();
    auto& v = Detach();
    return v.insert(v.cbegin() + offset, init);
  }

  iterator erase(const_iterator pos) {
    const difference_type offset = pos - vec().cbegin();
    auto& v = Detach();
    return v.erase(v.cbegin() + offset);
  }
  iterator erase(const_iterator first, const_iterator last) {
    const difference_type off1 = first - vec().cbegin();
    const difference_type off2 = last - vec().cbegin();
    auto& v = Detach();
    return v.erase(v.cbegin() + off1, v.cbegin() + off2);
  }

  void swap(CowVec& other) noexcept { data_.swap(other.data_); }

  friend bool operator==(const CowVec& a, const CowVec& b) {
    if (a.same_storage(b)) return true;
    return a.vec() == b.vec();
  }
  friend bool operator!=(const CowVec& a, const CowVec& b) { return !(a == b); }
  friend bool operator==(const CowVec& a, const std::vector<T>& b) { return a.vec() == b; }
  friend bool operator!=(const CowVec& a, const std::vector<T>& b) { return a.vec() != b; }
  friend bool operator==(const std::vector<T>& a, const CowVec& b) { return a == b.vec(); }
  friend bool operator!=(const std::vector<T>& a, const CowVec& b) { return a != b.vec(); }

 private:
  static const std::vector<T>& EmptyVec() noexcept {
    static const std::vector<T> kEmpty;
    return kEmpty;
  }

  std::vector<T>& Detach() {
    if (!data_) {
      data_ = std::make_shared<std::vector<T>>();
    } else if (data_.use_count() > 1) {
      data_ = std::make_shared<std::vector<T>>(*data_);
    }
    return *data_;
  }

  std::shared_ptr<std::vector<T>> data_;
};

}  // namespace gta6d
