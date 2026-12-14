#include <odr/internal/deflate/deflate_stream.hpp>

#include <stdexcept>
#include <utility>

namespace odr::internal::deflate {

InflatingIstream::Buffer::Buffer(std::unique_ptr<std::istream> source,
                                 const Format format)
    : m_source{std::move(source)}, m_inflater{format} {
  if (m_source == nullptr) {
    throw std::invalid_argument("InflatingIstream: source is nullptr");
  }
}

InflatingIstream::Buffer::int_type InflatingIstream::Buffer::underflow() {
  while (!m_inflater.finished()) {
    if (m_pending.empty()) {
      m_source->read(m_input.data(),
                     static_cast<std::streamsize>(m_input.size()));
      const auto count = static_cast<std::size_t>(m_source->gcount());
      if (count == 0) {
        throw std::runtime_error("deflate: stream ends early");
      }
      m_pending = std::string_view(m_input.data(), count);
    }
    Inflater::Step step = m_inflater.inflate(m_pending);
    if (step.consumed == 0 && step.output.empty() && !m_inflater.finished()) {
      throw std::runtime_error("deflate: stream makes no progress");
    }
    m_pending.remove_prefix(step.consumed);
    if (!step.output.empty()) {
      m_output = std::move(step.output);
      setg(m_output.data(), m_output.data(), m_output.data() + m_output.size());
      return traits_type::to_int_type(*gptr());
    }
  }
  return traits_type::eof();
}

InflatingIstream::InflatingIstream(std::unique_ptr<std::istream> source,
                                   const Format format)
    : std::istream(nullptr), m_buffer(std::move(source), format) {
  rdbuf(&m_buffer);
}

DeflatingOstream::Buffer::Buffer(std::ostream &sink, const Format format,
                                 const std::int32_t level)
    : m_sink{&sink}, m_deflater{format, level} {
  setp(m_input.data(), m_input.data() + m_input.size());
}

void DeflatingOstream::Buffer::write(const std::string &output) {
  m_sink->write(output.data(), static_cast<std::streamsize>(output.size()));
  if (!m_sink->good()) {
    throw std::runtime_error("deflate: cannot write to the sink");
  }
}

void DeflatingOstream::Buffer::drain() {
  if (pbase() == nullptr) {
    throw std::logic_error("deflate: deflater already finished");
  }
  const auto size = static_cast<std::size_t>(pptr() - pbase());
  write(m_deflater.deflate(std::string_view(pbase(), size)));
  setp(m_input.data(), m_input.data() + m_input.size());
}

DeflatingOstream::Buffer::int_type
DeflatingOstream::Buffer::overflow(const int_type c) {
  drain();
  if (!traits_type::eq_int_type(c, traits_type::eof())) {
    *pptr() = traits_type::to_char_type(c);
    pbump(1);
  }
  return traits_type::not_eof(c);
}

int DeflatingOstream::Buffer::sync() {
  drain();
  return 0;
}

void DeflatingOstream::Buffer::finish() {
  drain();
  write(m_deflater.finish());
  setp(nullptr, nullptr);
}

DeflatingOstream::DeflatingOstream(std::ostream &sink, const Format format,
                                   const std::int32_t level)
    : std::ostream(nullptr), m_buffer(sink, format, level) {
  rdbuf(&m_buffer);
}

void DeflatingOstream::finish() { m_buffer.finish(); }

} // namespace odr::internal::deflate
